/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "sys.h"

#ifndef INIT_PROGRAM
#define INIT_PROGRAM "shell"
#endif

int main(void)
{
    char path[] = "/" INIT_PROGRAM;
    char program[] = INIT_PROGRAM;
    char first[] = "111", second[] = "222", third[] = "333";
    char *argv[] = {program, first, second, third, 0};
    // 只有课程测试需要三项预置参数。
    if (program[0] != 't')
        argv[1] = 0;

    long pid = syscall(SYS_fork);
    if (pid == 0) {
        syscall(SYS_exec, path, argv);
        static const char failed[] = "initcode: exec failed\n";
        syscall(SYS_write, 2, sizeof(failed) - 1, failed);
        syscall(SYS_exit, 1);
    } else if (pid > 0) {
        int status = -1;
        if (syscall(SYS_wait, &status) == pid && status == 0) {
            static const char passed[] = "[lab9] init child exit=0\n";
            syscall(SYS_write, 1, sizeof(passed) - 1, passed);
        } else {
            static const char failed[] = "[lab9] init child failed\n";
            syscall(SYS_write, 2, sizeof(failed) - 1, failed);
        }
    } else {
        static const char failed[] = "initcode: fork failed\n";
        syscall(SYS_write, 2, sizeof(failed) - 1, failed);
    }
    for (;;) { }
}
