// SPDX-License-Identifier: GPL-2.0-only
// PugeZhangOS 教学实验，使用 Codex 辅助实现。
#include "help.h"
#include "kernel/mem/view.h"

_Static_assert(MEMVIEW_PAGES == 16, "the two holes are laid out in a 16-page window");

// 图和统计来自本进程的实际页表。低地址在左，连续空闲页组成一个空洞。
static int show(const char *name, int request, bool placed, uint32 mask)
{
    char map[MEMVIEW_PAGES + 1];
    int free = 0, gaps = 0, largest = 0, run = 0;
    for (int i = 0; i < MEMVIEW_PAGES; i++) {
        if (mask & (1u << i)) {
            map[i] = '#';
            run = 0;
        } else {
            map[i] = '.';
            free++;
            if (++run == 1)
                gaps++;
            if (run > largest)
                largest = run;
        }
    }
    map[MEMVIEW_PAGES] = 0;
    if (request == 0)
        fprintf(STDOUT, "[%s] start  ", name);
    else
        fprintf(STDOUT, "[%s] +%d %s", name, request, placed ? "OK   " : "NO   ");
    fprintf(STDOUT, "%s  free=%d gaps=%d largest=%d\n", map, free, gaps, largest);
    return largest;
}

// 先映射整段，再腾出 6 页和 3 页。所有后续请求均由内核自动选址。
static bool compare(uint32 mode, const char *name, const int *requests, int count)
{
    if (sys_memview(mode) != 0 ||
        sys_mmap(0, MEMVIEW_PAGES * PGSIZE) != MMAP_BEGIN ||
        sys_munmap(MMAP_BEGIN, 6 * PGSIZE) != 0 ||
        sys_munmap(MMAP_BEGIN + 8 * PGSIZE, 3 * PGSIZE) != 0)
        return false;

    uint64 mask = sys_memview(MEMVIEW_QUERY);
    if (mask != 0xf8c0)  // 只剩第 6、7、11 至 15 页
        return false;
    int largest = show(name, 0, true, mask);
    for (int i = 0; i < count; i++) {
        int n = requests[i];
        uint64 addr = sys_mmap(0, n * PGSIZE);
        uint64 after = sys_memview(MEMVIEW_QUERY);
        if (addr == 0) {
            // 只有确实放不下、而且失败没有改变页表时才显示 NO。
            if (n <= largest || after != mask)
                return false;
        } else {
            if (addr < MMAP_BEGIN || addr % PGSIZE ||
                addr > MMAP_BEGIN + (MEMVIEW_PAGES - n) * PGSIZE)
                return false;
            uint64 added = ((1ul << n) - 1) << ((addr - MMAP_BEGIN) / PGSIZE);
            if ((mask & added) || after != (mask | added))
                return false;
        }
        mask = after;
        largest = show(name, n, addr != 0, mask);
    }

    // 只回收真实存在的映射，第二轮从同一片空窗口开始。
    for (int i = 0; i < MEMVIEW_PAGES; i++)
        if ((mask & (1u << i)) && sys_munmap(MMAP_BEGIN + i * PGSIZE, PGSIZE) != 0)
            return false;
    return sys_memview(MEMVIEW_QUERY) == 0 && sys_memview(MEMVIEW_RESET) == 0;
}

static int parse_pages(const char *s)
{
    int pages = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9')
            return 0;
        pages = pages * 10 + *s - '0';
        if (pages > MEMVIEW_PAGES)
            return 0;
    }
    return pages;
}

void main(int argc, char **argv)
{
    int requests[ELF_MAXARGS] = {3, 5};
    int count = argc > 1 ? argc - 1 : 2;
    for (int i = 1; i < argc; i++) {
        requests[i - 1] = parse_pages(argv[i]);
        if (!requests[i - 1]) {
            fprintf(STDERR, "usage: memview [pages ...] (1-16 each)\n");
            sys_exit(2);
            return;
        }
    }
    fprintf(STDOUT, "[memview] 16 virtual pages, 4 KiB each. # mapped, . free, NO = no fit\n");
    bool ok = compare(MEMVIEW_FIRST, "first", requests, count) &&
              compare(MEMVIEW_BEST, "best", requests, count);
    fprintf(STDOUT, "[memview] %s\n", ok ? "PASS" : "FAIL");
    sys_exit(ok ? 0 : 1);
}
