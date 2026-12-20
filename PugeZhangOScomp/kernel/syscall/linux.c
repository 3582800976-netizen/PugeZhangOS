/* SPDX-License-Identifier: GPL-2.0-only
 * PugeZhangOS competition draft, implemented with Codex assistance.
 * Linux numbers follow include/uapi/asm-generic/unistd.h.
 * The linux-smoke build supports dup, write, getpid and exit.
 */
#ifdef LINUX_ABI
#include "mod.h"
#include "../proc/method.h"

#define LINUX_DUP 23
#define LINUX_WRITE 64
#define LINUX_EXIT 93
#define LINUX_GETPID 172
#define EBADF 9
#define EFAULT 14
#define EINVAL 22
#define EMFILE 24
#define ENOSYS 38

static uint64 linux_write(proc_t *p)
{
    uint64 fd = p->tf->a0;
    uint64 address = p->tf->a1;
    uint64 length = p->tf->a2;
    if (fd >= N_OPEN_FILE_PER_PROC || p->open_file[fd] == NULL ||
        !p->open_file[fd]->writbale)
        return (uint64)-EBADF;
    if (length == 0)
        return 0;
    length = MIN(length, 0x7ffff000ULL);
    if (address >= TRAPFRAME || length > TRAPFRAME - address)
        return (uint64)-EFAULT;
    // Validate every page before file_write can advance the shared offset.
    uint64 last = address + length - 1;
    for (uint64 page = ALIGN_DOWN(address, PGSIZE); page <= last; page += PGSIZE) {
        pte_t *entry = vm_getpte(p->pgtbl, page, false);
        if (entry == NULL || (*entry & (PTE_V | PTE_U | PTE_R)) !=
                             (PTE_V | PTE_U | PTE_R))
            return (uint64)-EFAULT;
    }
    uint32 written = file_write(p->open_file[fd], (uint32)length, address, true);
    return written == (uint32)-1 ? (uint64)-EINVAL : written;
}

uint64 linux_syscall(void)
{
    proc_t *p = myproc();
    switch (p->tf->a7) {
    case LINUX_DUP: {
        // 课程接口统一用 -1 表示失败。先验证旧描述符，再区分表满。
        if (arg_fd(0, NULL, NULL) < 0)
            return (uint64)-EBADF;
        uint64 fd = sys_dup();
        return fd == (uint64)-1 ? (uint64)-EMFILE : fd;
    }
    case LINUX_WRITE:
        return linux_write(p);
    case LINUX_GETPID:
        return p->pid;
    case LINUX_EXIT:
        printf("[linux-abi] exit status=%d\n", (int)(p->tf->a0 & 255));
        p->tf->a0 &= 255;
        return sys_exit();
    default:
        report_unknown_syscall();
        return (uint64)-ENOSYS;
    }
}
#endif
