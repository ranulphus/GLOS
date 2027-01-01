/* GLOS.CFG in the kernel (kernel/core/config.c; include/glos/config.h). */
#ifndef K_KCFG_H
#define K_KCFG_H
#include "types.h"

struct bootinfo;
struct bi_profile;

void kcfg_init(const struct bootinfo *bi);
int kcfg_loaded(void);
int kcfg_pending(void);              /* something is still to be written (GLOS.CFG or GLOS.DAT): glos exit waits */
int kcfg_settled(void);              /* GLOS.CFG's first read is over: the agent may start jobs */
int kcfg_get(const char *section, const char *key, char *out, u32 room);   /* 1 set, 0 the default, -1 no such */
/* ... as GLOS.CFG has it, whatever this start set aside (the start-up menu's F8: bootinfo's cfg_aside): what apps
   and glos config see and the Control Panel saves */
int kcfg_get_file(const char *section, const char *key, char *out, u32 room);
int kcfg_set(const char *section, const char *key, const char *value, char *why, u32 room);    /* CFG_ when, or -1;
                                           value NULL: unset */
int kcfg_profile(const char *name, struct bi_profile *p);       /* 0; -1 none; -2 the file not read (bi's) */
/* One key of the program's profile (phase F: joymap), into v: its length; -1 none (v ""). */
int kcfg_profile_key(const char *name, const char *key, char *v, u32 room);
int kcfg_direct_auto(const char *v);    /* a profile's direct as GLOS wrote it: 1 learned, 2 library, 0 else */
u32 kcfg_list(char *buf, u32 max);
u32 kcfg_sections(char *buf, u32 max);
u32 kcfg_keys(const char *section, char *buf, u32 max);  /* a section's "key = value" lines */
u32 kcfg_stat(char *buf, u32 max);
u32 kcfg_dir(char *out, u32 room);    /* GLOS's folder (GLOS.CFG's, GLOSK.BIN's), no slash at its end */
void kcfg_apply(const char *section, const char *key, const char *value);   /* a setting in effect now */
void kcfg_desktop_started(void);        /* [desktop] start's programs started */
int kcfg_shell_mode(void);              /* (2027-01-01, the dashboard's D1) this start's shell: 0 the desktop, 1 the
                                           dashboard, 2 the console (F8's or BOOTNEXT's, else [boot] shell) */
void kcfg_on_change(void (*apply)(const char *section, const char *key, const char *value));

struct region;
const struct region *kcfg_region(void); /* [region] as it is now (include/glos/region.h) */
int kcfg_layout(void);                  /* ... its keyboard layout, as keymap.h numbers them */

void schedule_fresh(const char *name);      /* an entry by this name was made just now (the API: not this start's) */
void schedule_init(const struct bootinfo *bi);  /* kernel/core/schedule.c: the schedule's runner (agent mode) */

#endif
