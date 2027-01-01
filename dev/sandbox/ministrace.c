/* ministrace.c — minimal ptrace syscall tracer for rename/link family.
 * Usage: ministrace OUTLOG CMD [ARGS...]
 * Non-blocking entry/exit pairing via per-task state (multithread safe).
 * Logs rename/renameat/renameat2/link/linkat/symlink/symlinkat/mount/unshare
 * (all results) and openat with O_CREAT/O_TMPFILE (failures only). */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAXTASKS 256
static FILE *out;

struct slot {
    pid_t pid;
    int in_entry;
    long scno;
    unsigned long a0, a1, a2, a3, a4;
};
static struct slot slots[MAXTASKS];

static struct slot *slot_for(pid_t pid) {
    int free_i = -1;
    for (int i = 0; i < MAXTASKS; i++) {
        if (slots[i].pid == pid) return &slots[i];
        if (free_i < 0 && slots[i].pid == 0) free_i = i;
    }
    if (free_i < 0) return NULL;
    slots[free_i].pid = pid;
    return &slots[free_i];
}

static void read_str(pid_t pid, unsigned long addr, char *buf, size_t cap) {
    size_t i = 0;
    if (!addr) { snprintf(buf, cap, "NULL"); return; }
    while (i + sizeof(long) < cap) {
        errno = 0;
        long w = ptrace(PTRACE_PEEKDATA, pid, addr + i, NULL);
        if (errno) break;
        memcpy(buf + i, &w, sizeof w);
        if (memchr(&w, 0, sizeof w)) return;
        i += sizeof(long);
    }
    buf[i < cap ? i : cap - 1] = 0;
}

static const char *nm(long n) {
    switch (n) {
    case SYS_rename: return "rename";
    case SYS_renameat: return "renameat";
    case SYS_renameat2: return "renameat2";
    case SYS_link: return "link";
    case SYS_linkat: return "linkat";
    case SYS_symlink: return "symlink";
    case SYS_symlinkat: return "symlinkat";
    case SYS_mount: return "mount";
    case SYS_unshare: return "unshare";
    case SYS_openat: return "openat";
    default: return NULL;
    }
}

static void emit(pid_t pid, struct slot *s, long ret) {
    char a[512] = "", b[512] = "";
    const char *name = nm(s->scno);
    if (!name) return;
    int want = s->scno != SYS_openat; /* openat: failures only */
    if (ret >= 0 && !want) return;
    switch (s->scno) {
    case SYS_rename:
    case SYS_link:
        read_str(pid, s->a0, a, sizeof a);
        read_str(pid, s->a1, b, sizeof b);
        fprintf(out, "[%d] %s(%s -> %s)", pid, name, a, b);
        break;
    case SYS_renameat:
    case SYS_renameat2:
    case SYS_linkat:
        read_str(pid, s->a1, a, sizeof a);
        read_str(pid, s->a3, b, sizeof b);
        fprintf(out, "[%d] %s(%s -> %s) flags=%llx", pid, name, a, b,
                (unsigned long long)(s->scno == SYS_linkat ? s->a4 : s->a3));
        break;
    case SYS_symlink:
        read_str(pid, s->a0, a, sizeof a);
        read_str(pid, s->a1, b, sizeof b);
        fprintf(out, "[%d] symlink(%s -> %s)", pid, a, b);
        break;
    case SYS_symlinkat:
        read_str(pid, s->a0, a, sizeof a);
        read_str(pid, s->a2, b, sizeof b);
        fprintf(out, "[%d] symlinkat(%s -> %s)", pid, a, b);
        break;
    case SYS_mount:
        read_str(pid, s->a0, a, sizeof a);
        read_str(pid, s->a1, b, sizeof b);
        fprintf(out, "[%d] mount(%s on %s)", pid, a, b);
        break;
    case SYS_unshare:
        fprintf(out, "[%d] unshare(flags=%llx)", pid, (unsigned long long)s->a0);
        break;
    case SYS_openat:
        read_str(pid, s->a1, a, sizeof a);
        fprintf(out, "[%d] openat(%s flags=%llx)", pid, a, (unsigned long long)s->a2);
        break;
    }
    if (ret < 0) fprintf(out, "  -> errno=%ld (%s)\n", -ret, strerror(-ret));
    else fprintf(out, "  -> ok\n");
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: ministrace LOG CMD...\n"); return 2; }
    out = fopen(argv[1], "w");
    if (!out) { perror("fopen"); return 2; }
    setvbuf(out, NULL, _IOLBF, 0);

    pid_t root = fork();
    if (root == 0) {
        ptrace(PTRACE_TRACEME, 0, NULL, NULL);
        raise(SIGSTOP);
        execvp(argv[2], argv + 2);
        perror("execvp");
        _exit(127);
    }
    int st;
    waitpid(root, &st, 0);
    ptrace(PTRACE_SETOPTIONS, root, 0,
           PTRACE_O_TRACESYSGOOD | PTRACE_O_TRACECLONE | PTRACE_O_TRACEFORK |
           PTRACE_O_TRACEVFORK);
    ptrace(PTRACE_SYSCALL, root, 0, 0);

    for (;;) {
        pid_t pid = waitpid(-1, &st, __WALL);
        if (pid < 0) break;
        if (WIFEXITED(st) || WIFSIGNALED(st)) {
            for (int i = 0; i < MAXTASKS; i++)
                if (slots[i].pid == pid) slots[i].pid = 0;
            if (pid == root) break;
            continue;
        }
        if (WIFSTOPPED(st) && (st >> 8) == (SIGTRAP | 0x80)) {
            struct user_regs_struct r;
            ptrace(PTRACE_GETREGS, pid, 0, &r);
            struct slot *s = slot_for(pid);
            if (s && !s->in_entry) {
                s->in_entry = 1;
                s->scno = r.orig_rax;
                s->a0 = r.rdi; s->a1 = r.rsi; s->a2 = r.rdx;
                s->a3 = r.r10; s->a4 = r.r8;
            } else if (s) {
                s->in_entry = 0;
                emit(pid, s, (long)r.rax);
            }
            ptrace(PTRACE_SYSCALL, pid, 0, 0);
        } else {
            ptrace(PTRACE_SYSCALL, pid, 0, 0);
        }
    }
    fprintf(out, "--- trace done\n");
    fclose(out);
    return 0;
}
