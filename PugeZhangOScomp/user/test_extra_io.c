/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "help.h"

static volatile uint32 bss_value;
static volatile uint32 initialized = 42;

static void check(bool condition, int step)
{
    if (!condition) {
        fprintf(STDERR, "lab9 edge check failed: %d\n", step);
        sys_exit(1);
        for (;;) { }
    }
}

void main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    check(bss_value == 0 && initialized == 42, 1);
    check(sys_open("/dev/stdout", OPEN_READ) == (uint32)-1, 2);
    check(sys_open("/dev/stdin", OPEN_WRITE) == (uint32)-1, 3);
    check(sys_close((uint32)-1) == (uint32)-1, 4);
    check(sys_brk(0x1000) == (uint64)-1, 5);

    char name[] = "/edge-data";
    const uint32 flags = OPEN_READ | OPEN_WRITE | OPEN_CREATE;
    uint32 fd = sys_open(name, flags);
    check(fd != (uint32)-1 && sys_write(fd, 4, "abcd") == 4, 6);
    check(sys_lseek(fd, 0, LSEEK_SET) == 0, 7);
    uint32 duplicate = sys_dup(fd);
    char byte = 0;
    check(duplicate != (uint32)-1 && sys_read(duplicate, 1, &byte) == 1 && byte == 'a', 8);
    check(sys_read(fd, 1, &byte) == 1 && byte == 'b', 9);
    check(sys_exec(name, 0) == (uint32)-1 && initialized == 42, 10);
    check(sys_exec("/test_1", (char **)1) == (uint32)-1, 11);
    check(sys_link(name, "/edge-alias") == 0, 12);
    check(sys_unlink(name) == 0 && sys_unlink("/edge-alias") == 0, 13);
    check(sys_open(name, OPEN_READ) == (uint32)-1, 14);
    file_stat_t stat;
    check(sys_fstat(fd, &stat) == 0 && stat.nlink == 0 && stat.size == 4 && stat.offset == 2, 15);

    uint32 pid = sys_fork();
    check(pid != (uint32)-1, 16);
    if (pid == 0) {
        initialized = 99;
        check(sys_read(fd, 1, &byte) == 1 && byte == 'c', 17);
        sys_exit(0);
        for (;;) { }
    }
    uint32 status = (uint32)-1;
    check(sys_wait(&status) == pid && status == 0 && initialized == 42, 18);
    check(sys_read(duplicate, 1, &byte) == 1 && byte == 'd', 19);
    check(sys_read(fd, 1, &byte) == 0 && sys_close(fd) == 0 && sys_close(duplicate) == 0, 20);
    uint32 root = sys_open("/", OPEN_READ);
    check(root != (uint32)-1 && sys_read(root, sizeof(dentry_t), (void *)1) == 0, 21);
    check(sys_get_dentries(root, (dentry_t *)1, sizeof(dentry_t)) == (uint32)-1, 22);
    check(sys_close(root) == 0, 23);
    fprintf(STDOUT, "[lab9-edge] PASS\n");
    sys_exit(0);
    for (;;) { }
}
