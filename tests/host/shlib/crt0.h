/* DJGPP's <crt0.h>, as much of it as sdk/gui/stub.c reads, for the stub's host test (tests/host/shlib_stub_test.c,
 * which defines the variables and sets them case by case). The flag's value is DJGPP 2.05's. */
#ifndef SHLIB_HOST_CRT0_H
#define SHLIB_HOST_CRT0_H

extern int _crt0_startup_flags;
#define _CRT0_FLAG_UNIX_SBRK 0x0800
extern int __crt0_argc;
extern char **__crt0_argv;

#endif
