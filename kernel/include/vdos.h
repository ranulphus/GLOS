/* The system VM's own DOS on a native boot (kernel/vm/vdos.c; docs/v1/native-dos.md, native boot, NB2). */
#ifndef K_VDOS_H
#define K_VDOS_H
#include "types.h"

struct bootinfo;
struct trapframe;

int vdos_c_bios(void);                  /* C: is read and written by the BIOS's calls (no driver of GLOS's has it) */
int vdos_usb_bios(void);                /* ... and may be a USB disk: the USB controllers are left to the BIOS */
int vdos_init(struct bootinfo *bi);     /* (vm_start, BI_F_NATIVE): the loader adopted, DOS's tables made; bootinfo's
                                           indos, sda and lol filled; 0, or -1 */
int vdos_on(void);
/* (2026-12-19) The system VM's current drive and a drive's folder, kept and put back around a job run in a folder of
   its own (agent.c: GLOS_JOB_RUN's dir, glos run's): the job's folder doesn't outlive it (an RD of it was refused
   as the current folder, DOS-GL's bench). A cd in a command line is the command's, and stays, as in DOS. */
struct vdos_cwd {
    u8 ok;
    u8 current, drive;
    char cwd[65];
};
void vdos_cwd_save(struct vdos_cwd *s, int drive);     /* drive: the job folder's (0 A:), or -1: the current one */
void vdos_cwd_restore(const struct vdos_cwd *s);
int vdos_current_folder(char *out, u32 room);   /* (N6g.5) the system VM's drive and folder, "C:\\TEST": 0, or -1 */                      /* 1 once it answers the system VM's INT 20h and 21h */
int vdos_drives_up(void);               /* 1 once its drives are mounted (its first DOS call): kfile.c */
void vdos_idle_flush(void);               /* (U7) the VM at its idle: volumes' writes left for later out when due
                                         (a removable drive's a second after its last write) */
struct glos_sys_drive;
struct glos_sys_open;
u32 vdos_drive_records(struct glos_sys_drive *o, u32 max);  /* (U7, API 2.35) SYS STAT's DRIVES */
u32 vdos_open_records(struct glos_sys_open *o, u32 max);    /* ... and OPEN_FILES */
/* INT n (20h, 21h): ret the program's return address, at the INT's own (a call made again after a wait),
   via_arpl when it came through the vector (a far call). */
void vdos_int(struct trapframe *tf, u8 n, u32 ret, u32 at, int via_arpl);
/* The window's depth while it is open (rm_nesting() as its nested call was made), else 0: the kill ends that nest
   (rm_nest_end) rather than killing into it, and the call in progress is given up (vdos.c, N7). */
int vdos_window_depth(void);                    /* the open window's nested call's depth (rm_nest_end's), 0: none */
int vdos_arpl(struct trapframe *tf);    /* a #UD at INT 21h's or 20h's ARPL: 1 if it was one, answered */

/* Native machines on the system VM's drives (N6a, kernel/vm/ndm.c): its fixed disks' volumes (no floppy drive, CD
   or disk that comes and goes: those are its alone yet) put in m's table as they are now, the others there taken
   out; how many. Each volume's lock keeps the machines' calls and the system VM's apart; a machine's disk work is
   done on its own thread (GLOS's IDE driver while the disk cache traps INT 13h) or posted to the VM thread (a
   BIOS's disk). */
struct dos_m;
struct fsv_vol;
int vdos_machine_drives(struct dos_m *m);
int vdos_machine_all(struct dos_m *m);          /* (N6g.2) ... and the floppies, USB disks and CD drives: a machine's */
int vdos_on_vm(int (*fn)(void *arg), void *arg);        /* (N6g.2) fn on the system VM's thread (posted if this
                                                   isn't it; it may run inside a call of that thread's): its answer */
/* The volume of a full DOS path's drive ("C:\..."), one of those, and the drive (0 A:): 0 if none. */
struct fsv_vol *vdos_machine_volume(const char *path, int *drive);
struct ata_dev;
int vdos_file_sectors(const char *path, struct ata_dev **dev, u32 *lba, u32 max);  /* (panics kept) a file's LBAs */
int vdos_path_ide(const char *path);    /* 1: path's drive a fixed one GLOS's own IDE driver reads */
/* (memory for DOS programs, 2026-12-08) A program file's kind, by exe.c's dos_exe_glos_kind: 1 a GLOS app, 2 a
   DOS-GL program, 0 neither, -1 not read. vdos_file_kind: a path on a volume ("\GAMES\X.EXE"); vdos_exe_kind: a
   name as the system VM's program gives it to EXEC (from the system VM's thread, its drives mounted; else -1). */
int vdos_file_kind(struct fsv_vol *v, const char *path);
int vdos_exe_kind(const char *name);

#endif
