/* SPDX-License-Identifier: GPL-2.0-only
 * Self-authored raw Linux RV64 ABI probe, with Codex assistance.
 * This is a local regression probe, independent of the official test suite.
 */
static inline long call(long number, long x, long y, long z)
{
    register long a0 asm("a0") = x;
    register long a1 asm("a1") = y;
    register long a2 asm("a2") = z;
    register long a7 asm("a7") = number;
    asm volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a7) : "memory");
    return a0;
}

__attribute__((section(".text.main"))) int main(void)
{
    const char passed[] = "[linux-probe] PASS\n";
    const char failed[] = "[linux-probe] FAIL\n";
    static const char duplicated[] = "[linux-probe] dup-write\n";
    static const char error[] = "[linux-probe] stderr\n";
    int good = call(172, 0, 0, 0) > 0;
    good &= call(64, -1, (long)passed, 1) == -9;
    good &= call(64, 0, (long)passed, 1) == -9;
    good &= call(64, 1, 0, 1) == -14;
    good &= call(64, 1, 0, 0) == 0;
    good &= call(64, 1, 0x3fffffdfffL, 2) == -14;
    good &= call(64, 1, (long)passed, 0x80000000L) == -14;
    good &= call(0x7fffffff, 0, 0, 0) == -38;
    good &= call(0x7fffffff, 0, 0, 0) == -38; // 仍须返回 ENOSYS，只记录一次

    // 标准流已占 0、1、2。验证最低可用编号、写权限和真实串口输出。
    good &= call(23, 3, 0, 0) == -9;
    long fd = call(23, 1, 0, 0);
    good &= fd == 3;
    good &= call(64, fd, (long)duplicated, sizeof(duplicated) - 1) == sizeof(duplicated) - 1;
    long input = call(23, 0, 0, 0);
    good &= input == 4 && call(64, input, (long)passed, 1) == -9;
    good &= call(64, 2, (long)error, sizeof(error) - 1) == sizeof(error) - 1;

    // 当前进程描述符表有 10 项。填满后，非法源仍应优先返回 EBADF。
    for (long next = 5; next < 10; next++)
        good &= call(23, fd, 0, 0) == next;
    good &= call(23, fd, 0, 0) == -24;
    good &= call(23, -1, 0, 0) == -9;
    if (good)
        good = call(64, 1, (long)passed, sizeof(passed) - 1) == sizeof(passed) - 1;
    if (!good)
        call(64, 1, (long)failed, sizeof(failed) - 1);
    call(93, good ? 0 : 1, 0, 0);
    call(64, 1, (long)failed, sizeof(failed) - 1);
    for (;;) { }
}
