# GLOS's command-line tools: all of DOS, the common Linux ones, an editor, the network

**Status: agreed by the owner (2026-11-27, the four answers under "Decided by the owner"); C1, C2 and C3 built by 2026-11-30 (CHKDSK's checker and EDIT's E4-E5 last); C4 and C5 after UAT.** The owner, 2026-11-27: "We've not talked
about CLI utilities much and we need to make sure we have everything covered from DOS and some modern Linux-esque
equivalents too. We need some kind of text editor, like EDIT.COM or nano, and we need full network management
capability. So all of DOS, plus common Linux equivalents."

Why it matters now: a native GLOS (phase G, [native-dos.md](native-dos.md)) ships no FreeDOS, so every DOS
external command a user expects (FIND, SORT, FC, EDIT, TREE ...) is missing there unless GLOS has it. (On a hosted
GLOS the DOS's own commands still ran, the shell's built-ins answering first for the ones it had; hosted mode
ended on 2026-12-12.)

## What there is today (main 0db53e6)

- **The shell's built-ins** (`sdk/shell/shell.c`, [shell.md](shell.md)): BREAK, CALL, CD/CHDIR, CHCP, CHOICE, CLS,
  COPY, CTTY, DATE, DEL/ERASE, DIR, ECHO, EXIT, FOR, GOTO, IF, LH/LOADHIGH, MD/MKDIR, PATH, PAUSE, PROMPT, RD/RMDIR,
  REM, REN/RENAME, SET, SHIFT, TIME, TRUENAME, TYPE, VER, VERIFY, VOL; and beyond COMMAND.COM: ATTRIB, XCOPY, MOVE,
  DELTREE, MORE, START, WHERE, HISTORY, HELP, DF, DU. Redirection and pipes are the shell's own.
- **GLOS's own commands** (the same names over SSH, in the Terminal and on the console): PS, KILL, LOG, STAT, RUN,
  CONFIG, DISPLAY, DESK, SHOT, REC, SECRETS, USB, JOY, CLIP, AUDIO, CACHE, IDLE, RESTART, REBOOT, SHUTDOWN, CLOCK,
  SYSMEM, NETWORK, DISK (partitions, FORMAT, INSTALL), DD, PCI, MTRR, SERVICES, DEVICES, NDOS, CDROM, SENDTEXT,
  SENDKEYS, SENDMOUSE.
- **Programs**: SSH, SFTP, SSHKEY, TELNET, SERIAL, FETCH (HTTP/HTTPS to a file), PKG; and the desktop's apps
  (Notepad, Files, Disk Tools, Monitor ...).
- **Pieces to reuse**: deflate (`apps/shared/deflate.h`, the PDF Viewer's), ZIP reading (`apps/pkg/zip.c`), the
  FAT checker (`kernel/fs/fat.c`, Disk Tools'), GLOS's resolver, lwIP's raw API (ICMP, UDP, TCP), the SHA-256 of
  TinySSH's crypto, the line editor (`sdk/shell/edit.c`).
- **The network from the command line**: only `NETWORK` (the card, its address, its counters) and
  `NETWORK resolve NAME`; settings through `CONFIG` ([net] keys, applied at the next start). No ping, route,
  connections list, DHCP renew, or live change.

## 1. All of DOS (MS-DOS 7.1's commands and DOS 6.22's that 7.1 dropped)

| Command | Today | Proposed |
|---|---|---|
| ATTRIB, XCOPY, MOVE, DELTREE, MORE, CHOICE, START | built-in | as is |
| DIR's switches | built-in (C1e, 2026-11-28: [shell.md](shell.md): /A /O /S /B /L /W /P /V /4, DIRCMD, /-X; hidden and system files left out without /A) | MS-DOS 7.1's lines (volume, serial, `bytes free`) when the shell's look is next changed |
| FIND, SORT | built-in (C1a, 2026-11-27: [shell.md](shell.md)) | FIND's /V /C /N /I; SORT's /R /+n, pipe-friendly |
| FC, COMP | built-in (C1b, 2026-11-27: [shell.md](shell.md)) | FC (text: /C /N /W; binary /B), COMP as FC /B's other face |
| TREE | built-in (C1c, 2026-11-27: [shell.md](shell.md)) | built-in (/F, /A) |
| LABEL | built-in (C1c; set by the kernel's `setlabel`, 2026-11-28: GLOS's own DOS and MS-DOS; beside FreeDOS it refuses, FreeDOS's kernel making no label by DOS's calls) | built-in (FAT volume label) |
| SUBST | missing | built-in, if GLOS's drive table can map a letter to a folder (native first) |
| MEM | built-in (C1c; its figures need the kernel's host's `mem`, `mem_blocks`), SYSMEM | MEM as a name for SYSMEM, MS-DOS's /C /F output where it makes sense |
| CHKDSK, SCANDISK | built-in (C1d, 2026-11-27; the FAT checker CK1-CK3, 2026-11-30: [shell.md](shell.md): MS-DOS 7.1's words, /F hosted and natively), Disk Tools | CHKDSK [d:] [/F] on the kernel's checker; SCANDISK an alias |
| FORMAT, FDISK, SYS | built-in names for DISK (C1d: DISK d: FORMAT, DISK d: BOOT, DISK) | the DOS names lead to DISK's verbs (DISK n FORMAT, DISK n PARTITIONS, DISK n INSTALL), with the same "what it will destroy" questions |
| DISKCOPY, DISKCOMP | missing | via DD and FC /B on floppies, or small built-ins |
| MODE | built-in (C1c) | MODE CON (columns/lines), MODE COMn (baud), MODE LPT; the rest says so |
| KEYB | built-in (C1c), CONFIG region | KEYB xx (layout now and saved) |
| DOSKEY | built-in (C1d: macros), HISTORY | macros (DOSKEY name=text), /HISTORY |
| EDIT | EDIT.EXE (C2 E1-E5, 2026-11-28 to 11-30: [edit.md](edit.md); the core, files, the look, menus, selection, find, help, nano's shortcut bar and settings, the mouse) | the editor (section 3) |
| EXPAND, EXTRACT | missing | EXPAND for single .CAB/compressed files; ZIP/UNZIP (section 2) cover archives |
| REPLACE, UNDELETE, PRINT | missing | REPLACE built-in; UNDELETE: no (FAT risks, little use); PRINT: later with printing |
| DEFRAG | built (the owner, 2026-11-30: before UAT; [defrag.md](defrag.md): D2 the shell's, natively; D3 Disk Tools' page next) | `DEFRAG d: [/F \| /U] [/H] [/Q]`, MS-DOS 6's text map; Disk Tools' page |
| DEBUG, QBASIC, MSD | missing | DEBUG: no (a program's, not a shell's); QBASIC: no; MSD: STAT and DEVICES already say it |
| HIMEM, EMM386, MSCDEX, SHARE, SETVER, NLSFUNC, SMARTDRV | drivers | GLOS is each of these itself (XMS, EMS, CD-ROM, cache, code pages): nothing to add |

## 2. The common Linux ones

Two ways to have them (owner's choice, question 1): names that lead to the DOS command (`ls` is `DIR`), or small
tools with the Linux flags and output people type from habit. Either way a Linux name never hides a DOS one
(`find` is Linux's, `FIND` DOS's: the shell is case-blind, so `find` stays DOS's FIND and the Linux one is reached as
`FINDF`, or only with Linux-style arguments: to be settled).

| Linux | Nearest today | Proposed |
|---|---|---|
| ls, cat, cp, mv, rm, mkdir, rmdir, touch, pwd | DIR, TYPE, COPY, MOVE, DEL, MD, RD, -, CD | ls (-l -a -R), cat, cp (-r), mv, rm (-r -f), touch, pwd |
| grep | - | grep (-i -n -v -r -c -l, fixed strings and simple regex) |
| head, tail, wc, uniq, cut, tr, tee | - | each, small, pipe-friendly; tail -f for a growing log |
| less | MORE | less: MORE with paging back and search |
| diff | - | diff -u (text), beside FC |
| find, which | WHERE | find PATH -name PAT [-type f/d], which = WHERE |
| ps, kill, top | PS, KILL, Monitor | top: a text Monitor (threads, sessions, memory) refreshed |
| df, du, free, uptime, uname, hostname | DF, DU, SYSMEM, STAT, VER | free, uptime, uname -a, hostname as names on those |
| env, export, alias, history, man | SET, -, -, HISTORY, HELP | env, alias (= DOSKEY macros), man = HELP's pages |
| date, sleep, watch, clear | DATE, -, -, CLS | sleep N, watch -n N cmd, clear |
| sha256sum, md5sum, hexdump/xxd | sha256sum, sha1sum, md5sum (2026-12-17) | xxd |
| tar, zip, unzip, gzip, gunzip | PKG reads ZIPs | ZIP/UNZIP (deflate already here), gzip/gunzip, tar (-c -x -t -z) |
| nano, vi | Notepad (desktop) | the editor (section 3); vi: no |
| curl, wget | FETCH | wget and curl -o as faces of FETCH (GET; curl -I, -X POST later) |
| ssh, scp, sftp, telnet, nc | SSH, SFTP, TELNET | scp (on SFTP's code), nc (TCP connect/listen) |

## 3. A text editor

One full-screen editor, `EDIT`, that runs everywhere the shell does: the PC's own console (text mode), the
Terminal app and SSH (VT100). Proposed look and keys (owner's choice, question 2):

- **EDIT.COM's look**: a menu bar (File, Edit, Search, Options, Help) by Alt or F10, mouse where there is one,
  shift+arrows to select, Ctrl+Ins/Shift+Ins/Shift+Del, a status line with the line and column;
- **nano's keys too**: Ctrl+O save, Ctrl+X exit, Ctrl+W find, Ctrl+K cut a line, Ctrl+U paste, Ctrl+G help, and
  the shortcut bar at the bottom when asked (`EDIT -n` or a setting).
- Files of any size the memory holds, CR LF or LF kept as found, tabs shown, code page 437/850 text, a file
  read-only when it is; Unicode not (DOS's code pages).
- Built on GLOS's terminal layer (the same cells and keys as the shell's line editor), so it is one program for
  the three screens. A program (EDIT.EXE beside GLOS) or a built-in: a program (it is big, and starts fast).

## 4. Network management

Everything the Control Panel's Network page does, and the usual tools, from the command line; changes apply at once
and are saved to GLOS.CFG (as CONFIG does), with the DOS/Windows names and the Linux ones on the same tools (owner's
choice, question 3):

| Windows / DOS | Linux | What |
|---|---|---|
| IPCONFIG [/ALL] [/RENEW] [/RELEASE] | ip addr, ifconfig | the cards, addresses, gateway, DNS, DHCP lease; renew/release now |
| NETSH-style: IPCONFIG /SET (or NETWORK SET) | ip addr add, ip route | a static address, mask, gateway, DNS, or DHCP again: live, and saved |
| PING host [-n N] [-l size] | ping -c N | ICMP echo through lwIP's raw API |
| TRACERT host | traceroute | TTL-stepped UDP/ICMP |
| NSLOOKUP name [server] | host, dig (short) | GLOS's resolver, and a server asked directly |
| NETSTAT [-a] [-n] [-r] | ss, netstat | TCP/UDP sockets (GLOS's and apps'), listeners, the route |
| ROUTE PRINT / ADD / DELETE | ip route | the gateway (lwIP has one route per card, plus default) |
| ARP -a [-d] | ip neigh | lwIP's ARP table |
| HOSTNAME [name] | hostname | the name now (mDNS) and saved |
| - | nc host port, nc -l port | TCP connect/listen for tests and transfers |
| CLOCK sync | ntpdate | SNTP now (CLOCK has it) |
| - | wget, curl | FETCH (section 2) |

Also: the cable link (SLIP/PLIP) and SSH's forwarding shown and changed the same way; a firewall is not proposed
(GLOS listens only where its services say: SERVICES and NETSTAT -a show them).

### C3's steps (2026-11-29)

What is there: `NETWORK` (the card, its address, counters; `NETWORK resolve`), lwIP with DHCP, DNS, IGMP (mDNS)
and the host name; `[net]` has `hostname`, `card` and the cable's keys, applied at the next start. No static
address, no raw PCBs (`LWIP_RAW` 0), no live change. The commands are GLOS's own (the kernel's shell host:
they need lwIP's state, read and changed on the net thread by `net_run`), each by its Windows name and its Linux
one; `nc` is a program (`NC.EXE`, API 2.2's sockets, a terminal program as SSH.EXE).

1. **C3a, addresses, live and saved:** `[net] address` (`dhcp`, or `a.b.c.d/nn`), `gateway`, `dns` (two at most),
   applied at once (the netif's address, DHCP stopped or started, the resolver's servers) and saved, as CONFIG
   SET does; the Control Panel's Network page gets the rows (its masks: gate 72's lesson). `IPCONFIG` (`/ALL`:
   the card, its MAC, DHCP's server and lease, DNS), `IPCONFIG /RENEW` and `/RELEASE`, `IPCONFIG /SET
   ADDRESS/NN [GATEWAY] [DNS ...]` and `IPCONFIG /SET DHCP`; `ip addr` (show, `add`, `del`), `ifconfig` (show);
   `HOSTNAME [name]` and `hostname` (the name now, mDNS's and DHCP's, and saved).
   *Built (2026-11-29):* `sdk/config/cfg.c` (the three keys, `hostname` now applied at once; `cfg_ip4`,
   `cfg_ip4_net`, `cfg_ip4_list`), `kernel/net/ipconf.c` (the commands' words, from a view of the interface:
   `tests/host/ipconf_test.c`), `kernel/net/net.c` (`addr_apply` on the net thread, from `kcfg_apply`'s hook so
   that a change applies with or without an app running), `kernel/ssh/sshd.c` (the commands) and
   `kernel/shell/shsess.c` (their names). Two things lwIP does that the commands work round: stopping DHCP
   gives the address back and takes it off the interface, which aborts every TCP connection on it, so an SSH
   session setting the address it already has by hand would end itself: DHCP is put out of its bound state
   first when the address stays (no release; the lease runs out). And DHCP giving the same address again
   changes nothing lwIP tells anyone about, so a watch on the net thread says it (`GLOS-NET dhcp ip=`). DHCP's
   name servers come back with every renewal: `[net] dns`'s are put back before each lookup. Loop A:
   `SSH_ONLY=netcli` (bf6 + ne2kpci, 486dx2 + ne2k, over SLiRP).
2. **C3b, ping and trace:** `LWIP_RAW` on; `PING host [-n N] [-l size] [-w ms] [-t]` and `ping [-c N] [-s size]
   [-W s]`, ICMP echo with the times and the summary as Windows and Linux say them; `TRACERT host` and
   `traceroute host`: echoes with the TTL stepped, the time-exceeded answers caught by the raw PCB. Ctrl+C ends
   them with the summary.
   *Built (2026-11-29):* LWIP_RAW on; kernel/net/ping.c (a raw ICMP PCB of the net thread's: echo requests out,
   and echo replies, "time exceeded" and "unreachable" quoting ours back, each with its tick) and kernel/net/
   pingfmt.c (the lines, host-tested: tests/host/ping_test.c); the commands in kernel/ssh/sshd.c, an echo at a
   time each answered or given up on. PING is Windows' (its name is DOS's: the owner's rule, where a Linux name
   clashes DOS's keeps it): -n, -l, -w, -t, -i, and Linux's -c, -s, -W taken too; TRACERT -h -w -d; traceroute -m
   -w -q -I -n (ICMP probes, not UDP; no names looked up back, so each address twice). Ctrl+C: a 03h on the SSH
   channel, or typed at the shell while the command runs (sshd_ask_break: the key goes to the command, and in a
   batch file the shell then asks to end it, as Windows' does). Times are the kernel's ticks (1/1024 s): PING's
   "<1ms" under one, traceroute's three decimals in steps of 0.976 ms. Loop A: `SSH_ONLY=ping` (SLiRP's gateway
   answers echoes) hosted and natively, bf6 and the 486DX2.
3. **C3c, the tables:** `NSLOOKUP name [server]`, `host name [server]` and `dig name [@server] +short` (GLOS's
   resolver, or a query of GLOS's own sent to the server named); `NETSTAT [-a] [-n] [-r]` and `ss -tuln` (lwIP's
   TCP and UDP PCBs: GLOS's and the apps' connections and listeners); `ARP -a`, `ARP -d` and `ip neigh`;
   `ROUTE PRINT`, `ROUTE ADD`/`DELETE` and `ip route` (the default gateway, and a few routes more by lwIP's
   route hook, saved as `[net] routes`).
   *Built (2026-11-30), the first half:* ARP -a / -g / -d and `ip neigh` [`flush all`] (lwIP's ARP cache, its
   settled entries; -d empties it, its entries back as they are needed; no static ones), NETSTAT [-a] [-n] and `ss`
   [-t] [-u] [-l] [-a] [-n] (lwIP's TCP and UDP PCBs, GLOS's and the apps'): kernel/net/nettab.c copies them on
   the net thread, kernel/net/tabfmt.c puts them in Windows' and Linux's columns (host-tested: tests/host/
   tab_test.c). Loop A: in `SSH_ONLY=ping`'s case (the gateway and the name server in the cache, this connection,
   the listener on 22, DHCP's and mDNS's UDP), hosted and natively.
   *Built (2026-11-30), the names:* NSLOOKUP [-type=A] [-port=N] name [server], `host` [-t A] [-p port] name
   [server] and `dig` [@server] [-p port] name [A] [+short]. lwIP's resolver gives one address and asks only the
   servers set, so a query of GLOS's own (kernel/net/dnsq.c: a UDP PCB on the net thread) goes to the server named,
   else the first one set; kernel/net/dnsfmt.c makes it (recursion asked) and reads the answer (names
   decompressed, A and CNAME records, the server's rcode), and prints each command's words: Windows' "Server:
   UnKnown" (GLOS asks no PTR of the server), Addresses and Aliases, "*** UnKnown can't find NAME: Non-existent
   domain"; host's "has address", "is an alias for", "not found: 3(NXDOMAIN)"; dig's +short and its answer section
   in dig's columns. Two tries of 2 s each. Exits: NSLOOKUP's and host's 0 with an address found, else 1; dig's 0
   with any answer, 9 with none. Not yet: an address's name (a PTR lookup), other record types, NSLOOKUP's
   interactive mode. Host-tested (tests/host/dns_test.c: the query's bytes, a canned answer with pointers, a pointer
   loop, a short answer, another query's id); Loop A: in `SSH_ONLY=ping`'s case, against a DNS server of the
   test's own on the host (dns_canned in tests/loopa/jobs.py, asked as 10.0.2.2 on a port of its own, so no
   internet is needed).
   *Built (2026-11-30), the routes:* ROUTE [-p] PRINT | ADD dest [MASK mask] gateway [METRIC n] | DELETE dest
   [MASK mask] | CHANGE ..., `ip route` [show | add NET/NN via ROUTER [metric N] | replace ... | del NET/NN] and
   NETSTAT -r. lwIP keeps one gateway a card, so its ETHARP_GET_GW hook asks kernel/net/route.c (on the net
   thread) for the router of a packet bound off the card's network: the longest prefix among GLOS's routes (eight
   at most; GLOS weighs no metrics, they are shown as given), else the default gateway. A route's router must be
   on the card's network, and its network whole under its mask (Windows' "(Destination & Mask) !=
   Destination"). ROUTE ADD's route lasts until GLOS stops; -p saves it as `[net] routes` ("192.168.5.0/24
   10.0.2.9, ..."; a Control Panel row, applied at once, read again whenever it changes); `ip route`'s are
   saved, as `ip addr`'s are, and `ip route add|del default` sets `[net] gateway`. kernel/net/routefmt.c prints
   Windows' table (the card's own routes, loopback's, GLOS's, sorted; Persistent Routes) and Linux's lines
   (host-tested: tests/host/route_test.c; the setting's reading in cfg_test). Loop A, in `SSH_ONLY=ping`'s case:
   a route to the host's own address (reached through SLiRP's NAT, where the test's DNS server answers too)
   through a router nobody is stops dig's answers, and deleting it brings them back; ROUTE -p's route in
   GLOS.CFG, `ip route`, NETSTAT -r, del, replace and the refusals.
   **Then, before C3b (the owner, 2026-11-29): long names in GLOS's own shell and SFTP.** GLOS's DOS has answered
   71xxh since 2026-11-23 and the apps use long names natively, but the shell's and SFTP's file calls are DOS's
   short ones (4Eh, 3Dh ...): DIR shows PROGRA~1 where Files shows "Program Files", and COPY, DEL and TYPE take
   only the short name. Their calls move to 71xxh where the DOS has them (71A0h asked), and DIR shows the long
   name in a column on the right as MS-DOS 7.1's does under Windows.
   *Built (2026-11-29):* the shell's `sh.lfn`, set by its host from 71A0h (with the session's first folder; a
   line that is only a program asks nothing). With it a folder's entries are long names, each with its 8.3 alias
   (`sh_dirent.sname`), and paths keep the case typed. DIR puts the alias in its columns and the long name on
   the right; /B gives the long names, /W the aliases. Patterns match either name ("*.HTM" finds index.html).
   CD stores each part of its path as its folder has it ("program files" and PROGRA~1 are "Program Files"). REN
   keeps the new name's case, and Tab puts a name with a space in quotes. The kernel's host makes the calls as
   71xxh: 714Eh/714Fh/71A1h (DOS dates), 716Ch, 7139h, 713Ah, 7141h, 7143h, 7147h, 7156h, 713Bh; a program goes
   to the agent and to EXEC by its 8.3 path (7160h). SFTP asks 71A0h at its start too: then a path's names may
   be long, keep their case, and its calls are 71xxh's (a directory's search a handle of 714Eh's, given back by
   71A1h). Hosted on FreeDOS or MS-DOS 7.1 without DOSLFN nothing changes. Tests: tests/shell/lfn.txt (the
   host's: aliases as Windows makes them), Loop A's `SSH_ONLY=lfn` natively (the shell and SFTP, bf6 and the
   486DX2).
4. **C3d, nc:** `nc host port` (a TCP connection, the terminal's bytes both ways), `nc -l port`, `-u` (UDP),
   `-w` (a time limit); for tests and for moving a file (`nc -l 9 > file`).
   *Built (2026-11-30):* `nc [-v] [-u] [-z] [-w s] host port` and `nc -l [-v] [-u] [-p] port`, OpenBSD's words
   ("Connection to H P port [tcp/*] succeeded!", "nc: connect to H port P (tcp) failed: Connection refused",
   "Listening on 0.0.0.0 P", "Connection received on A P"); -N, -q, -n, -4, -d and -k are taken and do nothing
   more. The connection is the apps' socket layer's (kernel/net/sock.c), used by the kernel through an app no
   program is (sock_kernel: its buffers kernel memory, never a selector's), with a half-close added
   (sock_shutdown: a FIN once the output has gone, as nc -N does at its input's end; lwIP's two orders of
   closing handled so no freed PCB is kept). The input's end ends nc's side; the other end's close ends nc.
   -l takes one connection (-u: answers the first sender); -w ends a connection not made, or idle, for that
   long. An SSH client's input is nc's from the first byte: a plain `nc ...` line runs on the client's channel
   itself (held: its window opens as the bytes go out, so a large input waits at the client, never dropped).
   Through GLOS's shell (a line with < > | & or %): the shell keeps the line's `> file` for a command of the
   server's until it ends (sh_ext_out: `NETSTAT > X.TXT` and pipes into FIND or SORT work now; before, the
   file was closed at once and the output went to the screen), and gives it the line's `< file` as its input
   (`nc host port < FILE`); at a terminal, what is typed goes to nc a line at a time, shown as typed (Enter,
   Backspace; Ctrl+C ends it; Ctrl+D or Ctrl+Z at a line's start ends its input); the desktop Terminal's
   typing too (shsess_write). Loop A: `SSH_ONLY=nc` (in the ssh suite), hosted and natively, bf6 and the
   486DX2: 100,000 bytes to a host server and their digest back; nc -lv on a forwarded port (200,000 bytes);
   refused; -zv; -w against an address nobody answers; UDP to an echo port; usage; a listening nc whose client
   is killed frees its port; NETSTAT -a > file and | FIND; nc -l > file and nc < file through the shell.

Each step: host tests where the logic is plain C (the commands' parsing and output against made-up states), a
Loop A case on the bf6 and the 486 (SLiRP answers ping and DNS; a second machine for nc and ARP), MS-DOS 7.1 has
none of these commands, so Windows' and Linux's usual output is followed.

### SSH's connections, and a reset from the console (2026-12-05)

The owner, 2026-12-04: "We need a way to reset the SSH pool from the console". A DOS program wedged on the P3;
its client's command and the commands queued behind it held GLOS's four connection slots, and every new
connection was refused (`GLOS-SSH refuse reason=busy`) until a power cycle.

- **`glos ssh`** (`GLOS SSH` at the shell): a line for each connection (its slot, the client's address, how long,
  `login`, `open` or `closing`, `sending` while output waits, `(this one)` for the asker's own), then where the
  ssh thread is (`in=`, as `GLOS-WARN ssh-stuck` names it), its turns and the commands running.
- **`glos ssh reset`** (`GLOS SSH RESET`): every connection but the asker's is closed at once, as if its client
  had gone: each channel's DOS job is killed (or taken off the queue), its shell ended, its files closed, and
  the client gets a TCP reset instead of waiting for queued output. Typed at the PC's own console (or a desktop
  Terminal), that is every connection; from an SSH shell or command, the asker's own is kept for its answer.
  The log says `GLOS-SSH reset closed=N by=ssh|console|hotkey`.
- **Ctrl+Alt+Shift+S** at the PC's keyboard does the same for every connection (the owner's choice, 2026-12-05).
  The kernel takes it, as it takes the kill hotkey (Ctrl+Alt+Shift+Esc): while a DOS program runs, or has wedged,
  the keyboard is the program's, and GLOS SSH RESET typed at the prompt never reaches GLOS's shell then.
- **A reset leaves no queued job to run:** a dropped client's shell has its job killed or taken off the queue at
  once, and no queued job begins until the reset has closed every connection.
- **A connection that finds the four slots taken** frees one whose session is over and whose output is all with
  TCP, rather than being refused as busy (a script's next command, straight after its last).
- **A refused connection is told why (2026-12-10).** Every slot held and none over, or the host key still being
  made at the first start: a line before SSH's version string (RFC 4253 4.2 allows it; `ssh -v` shows it as a
  "banner line"), then GLOS's half of the connection closed and what the client sends taken until it closes, so
  that the client reads the line instead of a reset. A reset with ping answering had looked exactly like a dead
  sshd: the P3 and bench A, 2026-12-09/10, whose four slots were idle ssh masters (`ControlPersist 3600` with no
  session), and whose "freeze" needed no power cycle.
- **An idle master gives way to a refused connection.** A refusal for busy closes the connection logged in with no
  channel open for longest, if that is 30 s or more (`GLOS-SSH idle-close slot=N idle=Ns`, close
  `why=idle-gave-way`), so that the client's next try gets in; its own client makes a new master when next used.
  Only then: an `ssh -N -L` tunnel with nothing flowing has no channel either, and stays while no one is turned away.
- **A new connection waits for the give-way (2026-12-18).** One that finds every slot taken is held for up to 5 s
  (`GLOS-SSH parked`) while the idlest master gives way or a closing slot frees, and then gets that slot and runs
  (`GLOS-SSH parked connection in slot=N after=Nms`), with no refusal and no retry: DOS-Ports' idle masters on
  athlon64. With no slot freed by then (none idle 30 s) it's refused as above. One waits at a time; a second is
  refused at once.
- **The ssh thread waits on nothing without a limit.** Console and SSH commands alike run on it, so a wait there
  is everyone's. Its one wait on a client, a full output ring, now ends after 20 s with no room: that connection
  is closed (`GLOS-WARN ssh-send-stalled`, close `why=stalled`). Its work for DOS (SFTP's files, jobs, sessions)
  is posted and looked at again each turn, never waited for, so a wedged VM holds a client's command, never the
  thread.

Loop A: `sshreset` in the ssh suite (bf6 and the 486DX2): `glos ssh` with four connections; a reset from SSH
closes the other three (a running job killed, a queued one never run); four held, a fifth refused, and
Ctrl+Alt+Shift+S pressed by the emulator's keys at that refusal closes all four. `sshfull` (bf6 and the 486DX2): four idle
masters (`ssh -M -N`), a fifth told "busy" with no reset, the master idle longest closed for it after 30 s, a try
again answered.

## Decided by the owner (2026-11-27, question tool)

1. **Linux names: "Real tools, Linux flags"**: small tools with the flags and output people type from habit (ls -la,
   grep -rin, tail -f, diff -u), sharing code with the DOS ones; where a name clashes with DOS, DOS keeps it.
2. **The editor: "EDIT's look + nano's keys"**: EDIT.COM's menus, mouse and selection, and nano's keys too, its
   shortcut bar on request.
3. **The network: "Both names, live + saved"**: the Windows/DOS names and the Linux ones on the same tools; changes
   apply at once and are saved to GLOS.CFG.
4. **When: "DOS+editor+network before UAT"**: C1, C2 and C3 join phase G's must-fix list before UAT; C4 (archives)
   and C5 (the Linux set) right after, before v1's release.

## In what order (proposed)

1. **C1, the DOS gaps a native GLOS feels first**: FIND, SORT, FC, TREE, LABEL, MEM, CHKDSK, MODE, KEYB, DOSKEY
   macros, FORMAT/FDISK/SYS names on DISK.
2. **C2, the editor** (EDIT).
3. **C3, the network tools** (IPCONFIG with live changes, PING, TRACERT, NSLOOKUP, NETSTAT, ROUTE, ARP, HOSTNAME,
   nc).
4. **C4, archives and checks**: ZIP/UNZIP, gzip, tar, sha256sum/md5sum, xxd, EXPAND. (sha256sum, sha1sum and
   md5sum came first, 2026-12-17, the owner's ask: shell built-ins, sdk/shell/digest.c, with GNU coreutils'
   output and flags: FILE..., -c LIST, --tag, --quiet, --status; tests/shell/sum.txt, tests/host/digest_test.c,
   Loop A's cli case against the host's hashlib.)
5. **C5, the Linux set** (as question 1 decides): ls, cat, grep, head/tail, wc, less, diff, find, top, ... and
   wget/curl, scp.

Each step: built-ins where small (the shell's library, shared by the console, the Terminal and SSH), programs where
big (EDIT, the archivers); MS-DOS 7.1's output followed where the reference disk has the command (DOSDIFF, as
ATTRIB and XCOPY were); host tests for each tool in `tests/shell/`, and a Loop A case per step.
