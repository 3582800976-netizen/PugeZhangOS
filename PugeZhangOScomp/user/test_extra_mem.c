// SPDX-License-Identifier: GPL-2.0-only
// PugeZhangOS 教学扩展回归，使用 Codex 辅助实现。
#include "help.h"
#include "kernel/mem/view.h"

static void check(bool condition, int line)
{
    if (!condition) {
        fprintf(STDERR, "[mem-edge] FAIL line %d\n", line);
        sys_exit(1);
        for (;;) { }
    }
}
#define CHECK(condition) check((condition), __LINE__)

static uint64 page(int i)
{
    return MMAP_BEGIN + (uint64)i * PGSIZE;
}

void main(int argc, char **argv)
{
    // 普通程序可跨过窗口末端。成功 exec 时旧映射和教学策略一起消失。
    CHECK(sys_memview(MEMVIEW_QUERY) == 0);
    CHECK(sys_mmap(page(16), PGSIZE) == page(16));
    CHECK(sys_memview(MEMVIEW_FIRST) == (uint64)-1);
    CHECK(sys_munmap(page(16), PGSIZE) == 0);
    if (argc == 2 && strncmp(argv[1], "after-exec", 11) == 0) {
        fprintf(STDOUT, "[mem-edge] PASS\n");
        sys_exit(0);
        return;
    }
    CHECK(sys_memview(99) == (uint64)-1);
    CHECK(sys_memview(MEMVIEW_BEST) == 0);
    CHECK(sys_mmap(0, 17 * PGSIZE) == 0);
    CHECK(sys_mmap(page(15), 2 * PGSIZE) == 0);
    CHECK(sys_mmap(page(16), PGSIZE) == 0);
    CHECK(sys_memview(MEMVIEW_QUERY) == 0);
    CHECK(sys_mmap(page(8), 5 * PGSIZE) == page(8));
    CHECK(sys_mmap(page(9), PGSIZE) == 0);
    CHECK(sys_memview(MEMVIEW_RESET) == (uint64)-1);
    CHECK(sys_memview(MEMVIEW_QUERY) == 0x1f00);
    volatile uint8 *marker = (volatile uint8 *)page(8);
    *marker = 42;
    uint32 pid = sys_fork();
    CHECK(pid != (uint32)-1);
    if (pid == 0) {
        CHECK(*marker == 42 && sys_memview(MEMVIEW_QUERY) == 0x1f00);
        *marker = 7;
        // 子进程继承最佳适应，末尾 3 页恰好放下。父进程页表保持独立。
        CHECK(sys_mmap(0, 3 * PGSIZE) == page(13));
        CHECK(sys_memview(MEMVIEW_QUERY) == 0xff00);
        CHECK(sys_mmap(page(16), PGSIZE) == 0);
        sys_exit(0);
        return;
    }
    uint32 status;
    CHECK(sys_wait(&status) == pid && status == 0);
    CHECK(*marker == 42 && sys_memview(MEMVIEW_QUERY) == 0x1f00);
    CHECK(sys_exec("/missing-program", NULL) == (uint32)-1);
    CHECK(sys_mmap(0, 2 * PGSIZE) == page(13));
    CHECK(sys_munmap(page(8), 7 * PGSIZE) == 0);
    // 两个 4 页空洞同样合适，优先较低的地址。跨过空洞释放要原子失败。
    CHECK(sys_mmap(page(4), 8 * PGSIZE) == page(4));
    CHECK(sys_mmap(0, 2 * PGSIZE) == page(0));
    CHECK(sys_munmap(page(0), 5 * PGSIZE) == (uint64)-1);
    CHECK(sys_memview(MEMVIEW_QUERY) == 0x0ff3);
    char *args[] = {"test_extra_mem", "after-exec", NULL};
    sys_exec("/test_extra_mem", args);
    CHECK(false);
}
