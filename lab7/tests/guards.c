#include "sys.h"

#define BLOCK_SIZE 4096
#define TEST_BLOCK 5000
#define FAR_BLOCK ((1U << 20) + 7) // 4 GiB + 7 blocks
#define CACHE_SIZE 8

static void require(int success, int step)
{
    if (!success) {
        syscall(SYS_print_str, "lab7-guard: FAIL step ");
        syscall(SYS_print_int, step);
        syscall(SYS_print_str, "\n");
        syscall(SYS_exit, step);
        for (;;) { }
    }
}

__attribute__((section(".text.entry"))) int main(void)
{
    long handles[CACHE_SIZE];
    char *page = (char *)syscall(SYS_mmap, 0, BLOCK_SIZE);
    require(page != 0, 1);
    char *cross = page + BLOCK_SIZE - 8;
    cross[0] = 'X';
    require(syscall(SYS_get_block, 0) == -1, 2);
    require(syscall(SYS_get_block, (1UL << 32) + TEST_BLOCK) == -1, 3);
    require(syscall(SYS_free_block, 0) == -1, 4);
    require(syscall(SYS_free_inode, 0) == -1, 5);

    for (int i = 0; i < CACHE_SIZE; i++) {
        handles[i] = syscall(SYS_get_block, TEST_BLOCK + i);
        require(handles[i] > 0, 6);
    }
    require(syscall(SYS_get_block, TEST_BLOCK + CACHE_SIZE) == -1, 7);
    long duplicate = syscall(SYS_get_block, TEST_BLOCK);
    require(duplicate > 0 && duplicate != handles[0], 8);
    require(syscall(SYS_put_block, duplicate) == 0 && syscall(SYS_put_block, duplicate) == -1, 9);
    require(syscall(SYS_read_block, handles[0], cross) == -1 && cross[0] == 'X', 10);
    require(syscall(SYS_write_block, handles[0], cross) == -1, 11);
    require(syscall(SYS_read_block, handles[0], page) == 0 && cross[0] == 0, 12);

    require(syscall(SYS_put_block, handles[CACHE_SIZE - 1]) == 0, 13);
    int pid = syscall(SYS_fork);
    require(pid >= 0, 14);
    if (pid == 0) {
        require(syscall(SYS_put_block, handles[0]) == -1, 15);
        require(syscall(SYS_get_block, TEST_BLOCK + CACHE_SIZE) > 0, 16);
        // The kernel has to release the reference during exit.
        syscall(SYS_exit, 0);
        for (;;) { }
    }
    int status = -1;
    require(syscall(SYS_wait, &status) == pid && status == 0, 17);
    long replacement = syscall(SYS_get_block, TEST_BLOCK + CACHE_SIZE + 1);
    require(replacement > 0, 18);
    require(syscall(SYS_put_block, replacement) == 0, 19);
    for (int i = 0; i < CACHE_SIZE - 1; i++)
        require(syscall(SYS_put_block, handles[i]) == 0, 20);
    require(syscall(SYS_flush_buffer, CACHE_SIZE) == 0, 21);

    page[0] = 'Z';
    long far = syscall(SYS_get_block, FAR_BLOCK);
    require(far > 0 && syscall(SYS_write_block, far, page) == 0, 22);
    require(syscall(SYS_put_block, far) == 0 && syscall(SYS_flush_buffer, CACHE_SIZE) == 0, 23);
    page[0] = 0;
    far = syscall(SYS_get_block, FAR_BLOCK);
    require(far > 0 && syscall(SYS_read_block, far, page) == 0 && page[0] == 'Z', 24);
    require(syscall(SYS_put_block, far) == 0, 25);
    syscall(SYS_print_str, "lab7-guard: PASS\n");
    for (;;) { }
}
