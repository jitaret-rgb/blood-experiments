/* linkfix.c — LD_PRELOAD shim: fall back to copy when link()/linkat() fails with
 * EXDEV (this sandbox fails cross-parent hardlinks with EXDEV even on one fs).
 * Set SHIM_LOG=path to append an audit line per intercepted call.
 * Set SHIM_FALLBACK=1 to enable the copy fallback (otherwise observe-only). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static void slog(const char *fmt, ...) {
    const char *p = getenv("SHIM_LOG");
    if (!p) return;
    int fd = open(p, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    va_list ap; va_start(ap, fmt);
    dprintf(fd, "[pid %d] ", (int)getpid());
    vdprintf(fd, fmt, ap);
    dprintf(fd, "\n");
    va_end(ap);
    close(fd);
}

static int fallback_on(void) {
    const char *p = getenv("SHIM_FALLBACK");
    return p && p[0] == '1';
}

static int copy_file(const char *src, const char *dst, mode_t mode) {
    int in = open(src, O_RDONLY);
    if (in < 0) return -1;
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, mode & 07777);
    if (out < 0) { close(in); return -1; }
    char buf[65536];
    ssize_t n;
    while ((n = read(in, buf, sizeof buf)) > 0) {
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = write(out, buf + off, n - off);
            if (w < 0) { close(in); close(out); return -1; }
            off += w;
        }
    }
    if (n < 0) { close(in); close(out); return -1; }
    fsync(out);
    close(in);
    close(out);
    return 0;
}

/* Resolve a (possibly relative) path against a dirfd to an absolute path. */
static void abspath_at(int dirfd, const char *path, char *out, size_t cap) {
    if (path[0] == '/') { snprintf(out, cap, "%s", path); return; }
    char base[4096];
    if (dirfd == AT_FDCWD) {
        if (!getcwd(base, sizeof base)) { snprintf(out, cap, "%s", path); return; }
    } else {
        char fdlink[64];
        snprintf(fdlink, sizeof fdlink, "/proc/self/fd/%d", dirfd);
        ssize_t m = readlink(fdlink, base, sizeof base - 1);
        if (m < 0) { snprintf(out, cap, "%s", path); return; }
        base[m] = 0;
    }
    snprintf(out, cap, "%s/%s", base, path);
}

static int copy_fallback(const char *src, const char *dst) {
    struct stat st;
    if (lstat(src, &st) != 0) { errno = ENOENT; return -1; }
    if (S_ISLNK(st.st_mode)) {
        char tgt[4096];
        ssize_t m = readlink(src, tgt, sizeof tgt - 1);
        if (m < 0) return -1;
        tgt[m] = 0;
        return symlink(tgt, dst);
    }
    if (!S_ISREG(st.st_mode)) { errno = EPERM; return -1; }
    return copy_file(src, dst, st.st_mode);
}

int link(const char *oldpath, const char *newpath) {
    static int (*real_link)(const char *, const char *) = NULL;
    if (!real_link) real_link = dlsym(RTLD_NEXT, "link");
    int r = real_link(oldpath, newpath);
    if (r == 0) return r;
    if (errno == EXDEV) {
        slog("link(%s -> %s) EXDEV%s", oldpath, newpath,
             fallback_on() ? " -> copy fallback" : " (observe only)");
        if (fallback_on()) return copy_fallback(oldpath, newpath);
    } else {
        slog("link(%s -> %s) errno=%d", oldpath, newpath, errno);
    }
    return r;
}

int linkat(int olddirfd, const char *oldpath, int newdirfd, const char *newpath, int flags) {
    static int (*real_linkat)(int, const char *, int, const char *, int) = NULL;
    if (!real_linkat) real_linkat = dlsym(RTLD_NEXT, "linkat");
    int r = real_linkat(olddirfd, oldpath, newdirfd, newpath, flags);
    if (r == 0) return r;
    if (errno == EXDEV) {
        char oabs[4608], nabs[4608];
        abspath_at(olddirfd, oldpath, oabs, sizeof oabs);
        abspath_at(newdirfd, newpath, nabs, sizeof nabs);
        slog("linkat(%s -> %s) EXDEV%s", oabs, nabs,
             fallback_on() ? " -> copy fallback" : " (observe only)");
        if (fallback_on()) return copy_fallback(oabs, nabs);
    } else {
        slog("linkat(%s -> %s) errno=%d", oldpath, newpath, errno);
    }
    return r;
}

static int rename_fallback(const char *src, const char *dst) {
    struct stat st;
    if (lstat(src, &st) != 0) { errno = ENOENT; return -1; }
    if (S_ISDIR(st.st_mode)) { errno = EPERM; return -1; }
    if (copy_fallback(src, dst) != 0) return -1;
    if (unlink(src) != 0) return -1;
    return 0;
}

int rename(const char *oldpath, const char *newpath) {
    static int (*real_rename)(const char *, const char *) = NULL;
    if (!real_rename) real_rename = dlsym(RTLD_NEXT, "rename");
    int r = real_rename(oldpath, newpath);
    if (r == 0) return r;
    if (errno == EXDEV) {
        slog("rename(%s -> %s) EXDEV%s", oldpath, newpath,
             fallback_on() ? " -> copy fallback" : " (observe only)");
        if (fallback_on()) return rename_fallback(oldpath, newpath);
    } else {
        slog("rename(%s -> %s) errno=%d", oldpath, newpath, errno);
    }
    return r;
}

int renameat(int olddirfd, const char *oldpath, int newdirfd, const char *newpath) {
    static int (*real_renameat)(int, const char *, int, const char *) = NULL;
    if (!real_renameat) real_renameat = dlsym(RTLD_NEXT, "renameat");
    int r = real_renameat(olddirfd, oldpath, newdirfd, newpath);
    if (r == 0) return r;
    if (errno == EXDEV) {
        char oabs[4608], nabs[4608];
        abspath_at(olddirfd, oldpath, oabs, sizeof oabs);
        abspath_at(newdirfd, newpath, nabs, sizeof nabs);
        slog("renameat(%s -> %s) EXDEV%s", oabs, nabs,
             fallback_on() ? " -> copy fallback" : " (observe only)");
        if (fallback_on()) return rename_fallback(oabs, nabs);
    } else {
        slog("renameat(%s -> %s) errno=%d", oldpath, newpath, errno);
    }
    return r;
}

int renameat2(int olddirfd, const char *oldpath, int newdirfd, const char *newpath, unsigned int flags) {
    static int (*real_renameat2)(int, const char *, int, const char *, unsigned int) = NULL;
    if (!real_renameat2) real_renameat2 = dlsym(RTLD_NEXT, "renameat2");
    int r = real_renameat2(olddirfd, oldpath, newdirfd, newpath, flags);
    if (r == 0) return r;
    if (errno == EXDEV) {
        char oabs[4608], nabs[4608];
        abspath_at(olddirfd, oldpath, oabs, sizeof oabs);
        abspath_at(newdirfd, newpath, nabs, sizeof nabs);
        slog("renameat2(%s -> %s) flags=%x EXDEV%s", oabs, nabs, flags,
             fallback_on() ? " -> copy fallback" : " (observe only)");
        if (fallback_on()) return rename_fallback(oabs, nabs);
    } else {
        slog("renameat2(%s -> %s) flags=%x errno=%d", oldpath, newpath, flags, errno);
    }
    return r;
}
