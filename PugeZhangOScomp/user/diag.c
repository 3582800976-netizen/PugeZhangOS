/* SPDX-License-Identifier: GPL-2.0-only
 * PugeZhangOS classroom demo, written with Codex assistance.
 */
#include "help.h"
#include "sys.h"

// 用一个未注册的调用号模拟缺失的复制接口。真正的课程 dup 仍然可用。
#define PROBE_NR 0x7fffffff
enum mode { FALLBACK, REQUIRED, DUP };

static int write_one(enum mode mode)
{
    uint32 fd;
    if (mode == DUP) {
        fd = sys_dup(STDOUT);
        if (fd == (uint32)-1 || fd <= STDERR)
            return 2;
    } else {
        if (syscall(PROBE_NR, STDOUT) != -1)
            return 2;
        // 同一个错误，两种用户态处理方法。只有第一种允许改用原描述符。
        if (mode == REQUIRED)
            return 1;
        fd = STDOUT;
    }

    fprintf(STDOUT, "[diag] write fd=%d -> ", (int)fd);
    bool written = sys_write(fd, 2, "X\n") == 2;
    if (mode == DUP && sys_close(fd) != 0)
        return 2;
    return written ? 0 : 2;
}

static bool run(enum mode mode, const char *name, uint32 expected)
{
    uint32 pid = sys_fork();
    if (pid == (uint32)-1) {
        fprintf(STDERR, "diag: fork failed\n");
        return false;
    }
    if (pid == 0) {
        sys_exit(write_one(mode));
        for (;;) { }
    }
    uint32 status;
    if (sys_wait(&status) != pid) {
        fprintf(STDERR, "diag: wait failed\n");
        return false;
    }
    fprintf(STDOUT, "[diag] %s pid=%d exit=%d\n", name, (int)pid, (int)status);
    return status == expected;
}

void main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    fprintf(STDOUT, "[diag] Try an unknown call with and without a fallback, then real dup.\n");
    bool ok = run(FALLBACK, "fallback", 0) &&
              run(REQUIRED, "required", 1) &&
              run(DUP, "dup", 0);
    fprintf(STDOUT, "[diag] %s\n", ok ? "PASS" : "FAIL");
    sys_exit(ok ? 0 : 1);
    for (;;) { }
}
