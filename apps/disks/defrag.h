/* Disk Tools' Defragment window (defrag.c; docs/v1/defrag.md, D3). */
#ifndef DISKS_DEFRAG_H
#define DISKS_DEFRAG_H

#include <glos/gui.h>

/* The window opened (or brought to the front), owned by `owner`; the first hard disk looked at. */
void defrag_open(struct gui_window *owner);
/* 1 while a run moves clusters (Disk Tools' other jobs wait; closing it asks). */
int defrag_running(void);

#endif
