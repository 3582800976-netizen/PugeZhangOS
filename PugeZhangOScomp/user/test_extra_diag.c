// SPDX-License-Identifier: GPL-2.0-only
// Diagnostic lifetime regression, implemented with Codex assistance.
#include "help.h"
#include "sys.h"
#define CHECK(c) do { if (!(c)) { fprintf(STDERR, "[diag-edge] FAIL line %d\n", __LINE__); sys_exit(1); } } while (0)
static void probe(void) {
    CHECK(syscall(0x7fffffff) == -1);
    CHECK(syscall(0x7ffffffe) == -1);
}
void main(int argc, char **argv) {
    probe();
    if (argc == 2 && strncmp(argv[1], "after-exec", 11) == 0) {
        fprintf(STDOUT, "[diag-edge] PASS\n"); sys_exit(0); return;
    }
    CHECK(sys_exec("/missing-program", NULL) == (uint32)-1);
    probe(); // Failed exec preserves the quota, so this must produce no extra log.
    uint32 pid = sys_fork(); CHECK(pid != (uint32)-1);
    if (pid == 0) { probe(); sys_exit(0); return; }
    uint32 status; CHECK(sys_wait(&status) == pid && status == 0);
    char *args[] = {"test_extra_diag", "after-exec", NULL};
    sys_exec("/test_extra_diag", args);
    CHECK(false);
}
