/* libglos's wrappers round the C library's functions (sdk/libglos/wrap.list), each in an object of its own
 * (2026-12-20, Desktop's S8 finding): sdk/libglos/gwone.c is built once for each name with GW_<name> defined, so a
 * program links only the wrappers its calls reach (the linker's --wrap turns a call of F into one of __wrap_F, which
 * pulls gw_F.o and with it the C library's F). As one object, every program with threads carried all of them and
 * all their C library functions: 16-31 KB. The lock itself and __exit's wrapper are gloswrap.c's. */

/* (the varargs forms' wrappers, the ones those with "..." call: each in an object of its own) */
int __wrap_vfprintf(FILE *f, const char *fmt, va_list ap);
int __wrap_vsprintf(char *s, const char *fmt, va_list ap);
int __wrap_vsnprintf(char *s, size_t n, const char *fmt, va_list ap);
int __wrap_vfscanf(FILE *f, const char *fmt, va_list ap);
int __wrap_vsscanf(const char *s, const char *fmt, va_list ap);

#define W(ret, name, params, args) \
    ret __real_##name params; \
    ret __wrap_##name params; \
    ret __wrap_##name params \
    { \
        ret r; \
        glos_libc_lock(); \
        r = __real_##name args; \
        glos_libc_unlock(); \
        return r; \
    }
#define WV(name, params, args) \
    void __real_##name params; \
    void __wrap_##name params; \
    void __wrap_##name params \
    { \
        glos_libc_lock(); \
        __real_##name args; \
        glos_libc_unlock(); \
    }
#define WF(name, params, last, call) \
    int __wrap_##name params; \
    int __wrap_##name params \
    { \
        va_list ap; \
        int r; \
        va_start(ap, last); \
        r = call; \
        va_end(ap); \
        return r; \
    }

#ifdef GW_malloc
/* ---- the wrapped functions */
W(void *, malloc, (size_t n), (n))
#endif
#ifdef GW_free
WV(free, (void *p), (p))
#endif
#ifdef GW_calloc
W(void *, calloc, (size_t n, size_t m), (n, m))
#endif
#ifdef GW_realloc
W(void *, realloc, (void *p, size_t n), (p, n))
#endif
#ifdef GW_fopen
W(FILE *, fopen, (const char *path, const char *mode), (path, mode))
#endif
#ifdef GW_freopen
W(FILE *, freopen, (const char *path, const char *mode, FILE *f), (path, mode, f))
#endif
#ifdef GW_fdopen
W(FILE *, fdopen, (int fd, const char *mode), (fd, mode))
#endif
#ifdef GW_fclose
W(int, fclose, (FILE *f), (f))
#endif
#ifdef GW_fflush
W(int, fflush, (FILE *f), (f))
#endif
#ifdef GW_fread
W(size_t, fread, (void *p, size_t size, size_t n, FILE *f), (p, size, n, f))
#endif
#ifdef GW_fwrite
W(size_t, fwrite, (const void *p, size_t size, size_t n, FILE *f), (p, size, n, f))
#endif
#ifdef GW_fgets
W(char *, fgets, (char *s, int n, FILE *f), (s, n, f))
#endif
#ifdef GW_fputs
W(int, fputs, (const char *s, FILE *f), (s, f))
#endif
#ifdef GW_fgetc
W(int, fgetc, (FILE *f), (f))
#endif
#ifdef GW_fputc
W(int, fputc, (int c, FILE *f), (c, f))
#endif
#ifdef GW_putc
/* (2026-11-26) The single-character ones too: GCC makes printf("\n") a call of putchar('\n'), and a line-buffered
   stream's newline is where its line is written, through DOS from the transfer buffer: unlocked, another thread's
   findfirst wrote its pattern over the line between the copy into the buffer and DOS's read (the Games Library's
   "C:\GAMES\KEEN\*.*" in place of "GAMES playing Blip", gate 46). getc and getchar fill through it as well. */
W(int, putc, (int c, FILE *f), (c, f))
#endif
#ifdef GW_putchar
W(int, putchar, (int c), (c))
#endif
#ifdef GW_getc
W(int, getc, (FILE *f), (f))
#endif
#ifdef GW_getchar
W(int, getchar, (void), ())
#endif
#ifdef GW_ungetc
W(int, ungetc, (int c, FILE *f), (c, f))
#endif
#ifdef GW_puts
W(int, puts, (const char *s), (s))
#endif
#ifdef GW_fseek
W(int, fseek, (FILE *f, long off, int whence), (f, off, whence))
#endif
#ifdef GW_ftell
W(long, ftell, (FILE *f), (f))
#endif
#ifdef GW_rewind
WV(rewind, (FILE *f), (f))
#endif
#ifdef GW_fgetpos
W(int, fgetpos, (FILE *f, fpos_t *pos), (f, pos))
#endif
#ifdef GW_fsetpos
W(int, fsetpos, (FILE *f, const fpos_t *pos), (f, pos))
#endif
#ifdef GW_setvbuf
W(int, setvbuf, (FILE *f, char *buf, int mode, size_t size), (f, buf, mode, size))
#endif
#ifdef GW_setbuf
WV(setbuf, (FILE *f, char *buf), (f, buf))
#endif
#ifdef GW_perror
WV(perror, (const char *s), (s))
#endif
#ifdef GW_remove
W(int, remove, (const char *path), (path))
#endif
#ifdef GW_rename
W(int, rename, (const char *from, const char *to), (from, to))
#endif
#ifdef GW_tmpfile
W(FILE *, tmpfile, (void), ())
#endif
#ifdef GW_vprintf
W(int, vprintf, (const char *fmt, va_list ap), (fmt, ap))
#endif
#ifdef GW_vfprintf
W(int, vfprintf, (FILE *f, const char *fmt, va_list ap), (f, fmt, ap))
#endif
#ifdef GW_vsprintf
W(int, vsprintf, (char *s, const char *fmt, va_list ap), (s, fmt, ap))
#endif
#ifdef GW_vsnprintf
W(int, vsnprintf, (char *s, size_t n, const char *fmt, va_list ap), (s, n, fmt, ap))
#endif
#ifdef GW_vfscanf
W(int, vfscanf, (FILE *f, const char *fmt, va_list ap), (f, fmt, ap))
#endif
#ifdef GW_vsscanf
W(int, vsscanf, (const char *s, const char *fmt, va_list ap), (s, fmt, ap))
#endif
#ifdef GW_printf
/* Those with a variable number of arguments: through the library's own va_list forms, wrapped above. */
WF(printf, (const char *fmt, ...), fmt, __wrap_vfprintf(stdout, fmt, ap))
#endif
#ifdef GW_fprintf
WF(fprintf, (FILE *f, const char *fmt, ...), fmt, __wrap_vfprintf(f, fmt, ap))
#endif
#ifdef GW_sprintf
WF(sprintf, (char *s, const char *fmt, ...), fmt, __wrap_vsprintf(s, fmt, ap))
#endif
#ifdef GW_snprintf
WF(snprintf, (char *s, size_t n, const char *fmt, ...), fmt, __wrap_vsnprintf(s, n, fmt, ap))
#endif
#ifdef GW_scanf
WF(scanf, (const char *fmt, ...), fmt, __wrap_vfscanf(stdin, fmt, ap))
#endif
#ifdef GW_fscanf
WF(fscanf, (FILE *f, const char *fmt, ...), fmt, __wrap_vfscanf(f, fmt, ap))
#endif
#ifdef GW_sscanf
WF(sscanf, (const char *s, const char *fmt, ...), fmt, __wrap_vsscanf(s, fmt, ap))
#endif
#ifdef GW_open
int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...)
{
    va_list ap;
    int mode, r;
    va_start(ap, flags);
    mode = va_arg(ap, int);             /* (read whether it was given or not, as the library's own does) */
    va_end(ap);
    glos_libc_lock();
    r = __real_open(path, flags, mode);
    glos_libc_unlock();
    return r;
}
#endif
#ifdef GW__chmod
int __real__chmod(const char *path, int func, ...);       /* (2026-12-16, parity plan G4: the toolkit's gui_set_attr) */
int __wrap__chmod(const char *path, int func, ...);
int __wrap__chmod(const char *path, int func, ...)
{
    va_list ap;
    int attr, r;
    va_start(ap, func);
    attr = va_arg(ap, int);             /* (read whether it was given or not: func 0 reads, 1 sets) */
    va_end(ap);
    glos_libc_lock();
    r = __real__chmod(path, func, attr);
    glos_libc_unlock();
    return r;
}
#endif
#ifdef GW_creat
W(int, creat, (const char *path, mode_t mode), (path, mode))
#endif
#ifdef GW_close
W(int, close, (int fd), (fd))
#endif
#ifdef GW_read
W(ssize_t, read, (int fd, void *buf, size_t n), (fd, buf, n))
#endif
#ifdef GW_write
W(ssize_t, write, (int fd, const void *buf, size_t n), (fd, buf, n))
#endif
#ifdef GW_lseek
W(off_t, lseek, (int fd, off_t off, int whence), (fd, off, whence))
#endif
#ifdef GW_dup
W(int, dup, (int fd), (fd))
#endif
#ifdef GW_dup2
W(int, dup2, (int fd, int to), (fd, to))
#endif
#ifdef GW_unlink
W(int, unlink, (const char *path), (path))
#endif
#ifdef GW_stat
W(int, stat, (const char *path, struct stat *st), (path, st))
#endif
#ifdef GW_fstat
W(int, fstat, (int fd, struct stat *st), (fd, st))
#endif
#ifdef GW_access
W(int, access, (const char *path, int mode), (path, mode))
#endif
#ifdef GW_mkdir
W(int, mkdir, (const char *path, mode_t mode), (path, mode))
#endif
#ifdef GW_rmdir
W(int, rmdir, (const char *path), (path))
#endif
#ifdef GW_chdir
W(int, chdir, (const char *path), (path))
#endif
#ifdef GW_getcwd
W(char *, getcwd, (char *buf, size_t n), (buf, n))
#endif
#ifdef GW_chmod
W(int, chmod, (const char *path, mode_t mode), (path, mode))
#endif
#ifdef GW_utime
W(int, utime, (const char *path, const struct utimbuf *t), (path, t))     /* (the toolkit's copies keep dates) */
#endif
#ifdef GW_ftruncate
W(int, ftruncate, (int fd, off_t n), (fd, n))
#endif
#ifdef GW_fsync
W(int, fsync, (int fd), (fd))
#endif
#ifdef GW_opendir
W(DIR *, opendir, (const char *path), (path))
#endif
#ifdef GW_readdir
W(struct dirent *, readdir, (DIR *d), (d))
#endif
#ifdef GW_closedir
W(int, closedir, (DIR *d), (d))
#endif
#ifdef GW_rewinddir
WV(rewinddir, (DIR *d), (d))
#endif
#ifdef GW_findfirst
W(int, findfirst, (const char *path, struct ffblk *ff, int attr), (path, ff, attr))
#endif
#ifdef GW_findnext
W(int, findnext, (struct ffblk *ff), (ff))
#endif
#ifdef GW_rand
W(int, rand, (void), ())
#endif
#ifdef GW_srand
WV(srand, (unsigned seed), (seed))
#endif
