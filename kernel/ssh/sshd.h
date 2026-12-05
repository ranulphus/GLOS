/* The SSH server in the kernel (sshd.c). */
#ifndef K_SSHD_H
#define K_SSHD_H

struct bootinfo;

void sshd_start(const struct bootinfo *bi);    /* the ssh thread; nothing without a host key */
int sshd_on(void);                              /* there is a host key: SSH answers */
int sshd_unsent(void);                          /* something for a client has still to leave the PC */
void sshd_reset_hotkey(void);                   /* (any context: the keyboard's Ctrl+Alt+Shift+S) every SSH
                                                   connection closed, as `glos ssh reset` at the console does */
u32 sshd_turns(void);                           /* the turns the SSH thread has finished */
u32 sshd_commands(void);                        /* its sessions that run a command and have not ended */
int sshd_ending(void);                          /* a client has still to answer an ended program's channel close */
struct shsess;
int sshd_ask(struct shsess *s, const char *line);       /* a shell's session asks for one of the server's commands
                                                   (`glos NAME ...`): 0 (shsess_feed() with what it writes, then
                                                   shsess_fed() with its exit code), or -1: no room */
void sshd_ask_break(struct shsess *s);          /* ... Ctrl+C typed while it runs (C3b: PING -t, TRACERT) */
void sshd_ask_gone(struct shsess *s);           /* ... and has gone before its end */
/* (C3d) Input for it, where it takes input (nc): wants 1 once it does; input the bytes taken (0: no room yet, the
   session poked once there is; any thread), typed at a terminal or not (a file's); eof: its input has ended. */
int sshd_ask_wants(struct shsess *s);
u32 sshd_ask_input(struct shsess *s, const u8 *d, u32 n, int typed);
void sshd_ask_eof(struct shsess *s);
void sshd_net_start(void (*kick)(void));        /* the net thread, after lwIP is up: listen on 22 */
void sshd_net_poll(void);                       /* the net thread, every turn */
void sshd_wake(void);                           /* the ssh thread to take a turn (VNC's damage: M10) */
void sshd_turn_at(unsigned tick);               /* ... and again at that tick at the latest (VNC's keys) */

#endif
