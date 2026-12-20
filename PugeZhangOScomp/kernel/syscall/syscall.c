/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"

#ifndef LINUX_ABI
static uint64 (*const syscalls[SYS_MAX_NUM + 1])(void) = {
    [SYS_brk] sys_brk,
    [SYS_mmap] sys_mmap,
    [SYS_munmap] sys_munmap,
    [SYS_fork] sys_fork,
    [SYS_wait] sys_wait,
    [SYS_exit] sys_exit,
    [SYS_sleep] sys_sleep,
    [SYS_getpid] sys_getpid,
    [SYS_exec] sys_exec,
    [SYS_open] sys_open,
    [SYS_close] sys_close,
    [SYS_read] sys_read,
    [SYS_write] sys_write,
    [SYS_lseek] sys_lseek,
    [SYS_dup] sys_dup,
    [SYS_fstat] sys_fstat,
    [SYS_get_dentries] sys_get_dentries,
    [SYS_mkdir] sys_mkdir,
    [SYS_chdir] sys_chdir,
    [SYS_print_cwd] sys_print_cwd,
    [SYS_link] sys_link,
    [SYS_unlink] sys_unlink,
    [SYS_memview] sys_memview,
};

#endif

// 每个进程的每次程序装入只提醒一次，避免反复探测的程序占满串口。
// trap_user_handler 已将返回地址前移 4 字节，这里还原触发 ecall 的地址。
void report_unknown_syscall(void)
{
    proc_t *p = myproc();
    if (p->reported_unknown)
        return;
    p->reported_unknown = true;
#ifdef LINUX_ABI
    const char *tag = "linux-abi";
#else
    const char *tag = "syscall";
#endif
    printf("[%s] unsupported pid=%d nr=%x pc=%x\n", tag, p->pid,
           p->tf->a7, p->tf->user_to_kern_epc - 4);
}

void syscall(void)
{
    proc_t *p = myproc();
    assert(p != NULL && p->tf != NULL, "syscall: missing process context");
#ifdef LINUX_ABI
    uint64 result = linux_syscall();
#else
    uint64 number = p->tf->a7;
    uint64 result = (uint64)-1;
    if (number <= SYS_MAX_NUM && syscalls[number] != NULL)
        result = syscalls[number]();
    else
        report_unknown_syscall();
#endif
    // Successful exec has already installed a new trapframe.
    p->tf->a0 = result;
}

/*
    其他用于读取传入参数的函数
    参数分为两种,第一种是数据本身,第二种是指针
    第一种使用tf->ax传递
    第二种使用uvm_copyin 和 uvm_copyinstr 进行传递
*/

// 读取 n 号参数,它放在 an 寄存器中
static uint64 arg_raw(int n)
{
    proc_t *proc = myproc();

    switch (n)
    {
    case 0:
        return proc->tf->a0;
    case 1:
        return proc->tf->a1;
    case 2:
        return proc->tf->a2;
    case 3:
        return proc->tf->a3;
    case 4:
        return proc->tf->a4;
    case 5:
        return proc->tf->a5;
    default:
        panic("arg_raw: illegal arg num");
        return -1;
    }
}

// 读取 n 号参数, 作为 uint32 存储
void arg_uint32(int n, uint32 *ip)
{
    *ip = arg_raw(n);
}

// 读取 n 号参数, 作为 uint64 存储
void arg_uint64(int n, uint64 *ip)
{
    *ip = arg_raw(n);
}

// 读取 n 号参数指向的字符串到 buf, 字符串最大长度是 maxlen
int arg_str(int n, char *buf, int maxlen)
{
    proc_t *p = myproc();
    uint64 addr;
    arg_uint64(n, &addr);

    if (buf == NULL || maxlen <= 0)
        return -1;
    return uvm_copyin_str(p->pgtbl, (uint64)buf, addr, (uint32)maxlen);
}

int arg_fd(int n, uint32 *pfd, file_t **pfile)
{
    uint64 fd;
    arg_uint64(n, &fd);
    proc_t *p = myproc();
    if (fd >= N_OPEN_FILE_PER_PROC || p->open_file[fd] == NULL)
        return -1;
    if (pfd != NULL)
        *pfd = (uint32)fd;
    if (pfile != NULL)
        *pfile = p->open_file[fd];
    return 0;
}
