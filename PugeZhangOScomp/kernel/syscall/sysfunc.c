/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../proc/method.h"
#include "../fs/mod.h"
#include "../trap/method.h"

/*
    用户堆空间伸缩
    uint64 new_heap_top (如果是0, 代表查询当前堆顶位置)
    成功返回new_heap_top, 失败返回-1
*/
uint64 sys_brk()
{
    proc_t *p = myproc();
    uint64 requested;
    arg_uint64(0, &requested);
    if (requested == 0 || requested == p->heap_top)
        return p->heap_top;
    if (requested < p->heap_floor || requested > MMAP_BEGIN)
        return (uint64)-1;
    uint64 delta = requested > p->heap_top ? requested - p->heap_top : p->heap_top - requested;
    if (delta > 0xffffffffULL)
        return (uint64)-1;
    uint64 result = requested > p->heap_top
        ? uvm_heap_grow(p->pgtbl, p->heap_top, (uint32)delta, PTE_U | PTE_R | PTE_W)
        : uvm_heap_ungrow(p->pgtbl, p->heap_top, (uint32)delta);
    if (result != requested)
        return (uint64)-1;
    p->heap_top = result;
    return result;
}

/*
    增加一段内存映射
    uint64 start 起始地址
    uint32 len   范围 (字节,需检查是否是page-aligned)
    成功返回映射空间的起始地址, 失败返回0
*/
uint64 sys_mmap()
{
    uint64 begin, len;
    arg_uint64(0, &begin);
    arg_uint64(1, &len);
    if (len == 0 || len > 0xffffffffULL || len % PGSIZE != 0)
        return 0;
    return uvm_mmap(begin, (uint32)(len / PGSIZE), PTE_U | PTE_R | PTE_W);
}

/*
    解除一段内存映射
    uint64 start 起始地址
    uint32 len   范围 (字节, 需检查是否是page-aligned)
    成功返回0 失败返回-1
*/
uint64 sys_munmap()
{
    uint64 begin, len;
    arg_uint64(0, &begin);
    arg_uint64(1, &len);
    if (len == 0 || len > 0xffffffffULL || len % PGSIZE != 0)
        return (uint64)-1;
    return (uint64)(int64)uvm_munmap(begin, (uint32)(len / PGSIZE));
}

// 观察窗口只影响调用进程。已有映射时禁止改变边界，以免把活跃页留在窗口外。
uint64 sys_memview(void)
{
    proc_t *p = myproc();
    uint64 mode;
    arg_uint64(0, &mode);
    if (mode == MEMVIEW_QUERY)
        return uvm_mmap_bitmap(p->pgtbl);
    if (p->mmap != NULL ||
        (mode != MEMVIEW_FIRST && mode != MEMVIEW_BEST && mode != MEMVIEW_RESET))
        return (uint64)-1;
    p->mmap_mode = (enum memview_mode)mode;
    return 0;
}

/*
    进程复制
    返回子进程的pid
*/
uint64 sys_fork()
{
    return (uint64)(int64)proc_fork();
}

/*
    等待子进程退出
    uint64 addr_exit_state
*/
uint64 sys_wait()
{
    uint64 address;
    arg_uint64(0, &address);
    return (uint64)(int64)proc_wait(address);
}

/*
    进程退出
    int exit_code
    不返回
*/
uint64 sys_exit()
{
    uint32 status;
    arg_uint32(0, &status);
    proc_exit((int32)status);
    panic("sys_exit: returned");
    return (uint64)-1;
}

/*
    让进程睡眠一段时间
    uint32 ntick (1个tick大约0.1秒)
    成功返回0
*/
uint64 sys_sleep()
{
    uint64 ticks;
    arg_uint64(0, &ticks);
    if (ticks > 0xffffffffULL)
        return (uint64)-1;
    timer_wait(ticks);
    return 0;
}

/*
    返回当前进程的pid
*/
uint64 sys_getpid()
{
    proc_t *p = myproc();
    assert(p != NULL, "sys_getpid: no current process");
    return (uint64)p->pid;
}

static bool uint32_arg(int n, uint32 *value)
{
    uint64 raw;
    arg_uint64(n, &raw);
    if (raw > 0xffffffffULL)
        return false;
    *value = (uint32)raw;
    return true;
}

uint64 sys_exec()
{
    char path[STR_MAXLEN + 1];
    if (arg_str(0, path, sizeof(path)) < 0)
        return (uint64)-1;
    uint64 user_argv;
    arg_uint64(1, &user_argv);
    char *argv[ELF_MAXARGS + 1];
    if (user_argv == 0) {
        argv[0] = NULL;
        return (uint64)(int64)proc_exec(path, argv);
    }
    if (user_argv >= TRAPFRAME)
        return (uint64)-1;
    char *strings = pmem_alloc(true);
    if (strings == NULL)
        return (uint64)-1;
    pgtbl_t old = myproc()->pgtbl;
    int result = -1;
    for (uint32 i = 0; i <= ELF_MAXARGS; i++) {
        uint64 pointer;
        uint64 slot = user_argv + (uint64)i * sizeof(pointer);
        if (slot > TRAPFRAME - sizeof(pointer) ||
            uvm_copyin(old, (uint64)&pointer, slot, sizeof(pointer)) < 0)
            break;
        if (pointer == 0) {
            argv[i] = NULL;
            result = proc_exec(path, argv);
            break;
        }
        if (i == ELF_MAXARGS)
            break;
        argv[i] = strings + i * ELF_MAXARG_LEN;
        if (uvm_copyin_str(old, (uint64)argv[i], pointer, ELF_MAXARG_LEN) < 0)
            break;
    }
    pmem_free((uint64)strings, true);
    return (uint64)(int64)result;
}

static int free_descriptor(proc_t *p)
{
    for (int fd = 0; fd < N_OPEN_FILE_PER_PROC; fd++)
        if (p->open_file[fd] == NULL)
            return fd;
    return -1;
}

uint64 sys_open()
{
    char path[STR_MAXLEN + 1];
    uint32 mode;
    proc_t *p = myproc();
    int fd = free_descriptor(p);
    if (fd < 0 || arg_str(0, path, sizeof(path)) < 0 || !uint32_arg(1, &mode))
        return (uint64)-1;
    file_t *file = file_open(path, mode);
    if (file == NULL)
        return (uint64)-1;
    p->open_file[fd] = file;
    return (uint64)fd;
}

uint64 sys_close()
{
    file_t *file;
    uint32 fd;
    if (arg_fd(0, &fd, &file) < 0)
        return (uint64)-1;
    myproc()->open_file[fd] = NULL;
    file_close(file);
    return 0;
}

static uint64 io(bool write)
{
    file_t *file;
    uint32 length;
    uint64 address;
    if (arg_fd(0, NULL, &file) < 0 || !uint32_arg(1, &length))
        return 0;
    arg_uint64(2, &address);
    if (address >= TRAPFRAME || length > TRAPFRAME - address)
        return 0;
    uint32 count = write ? file_write(file, length, address, true)
                         : file_read(file, length, address, true);
    return count == (uint32)-1 ? 0 : count;
}

uint64 sys_read()
{
    return io(false);
}

uint64 sys_write()
{
    return io(true);
}

static uint64 negative_on_error(uint32 result)
{
    return result == (uint32)-1 ? (uint64)-1 : result;
}

uint64 sys_lseek()
{
    file_t *file;
    uint32 offset, flag;
    if (arg_fd(0, NULL, &file) < 0 || !uint32_arg(1, &offset) || !uint32_arg(2, &flag))
        return (uint64)-1;
    return negative_on_error(file_lseek(file, offset, flag));
}

uint64 sys_dup()
{
    file_t *file;
    proc_t *p = myproc();
    int fd = free_descriptor(p);
    if (fd < 0 || arg_fd(0, NULL, &file) < 0)
        return (uint64)-1;
    file_t *ref = file_dup(file);
    if (ref == NULL)
        return (uint64)-1;
    p->open_file[fd] = ref;
    return (uint64)fd;
}

uint64 sys_fstat()
{
    uint64 dst;
    file_t *file;
    if (arg_fd(0, NULL, &file) < 0)
        return (uint64)-1;
    arg_uint64(1, &dst);
    return negative_on_error(file_get_stat(file, dst));
}

uint64 sys_get_dentries()
{
    file_t *file;
    uint64 dst;
    uint32 length;
    if (arg_fd(0, NULL, &file) < 0 || !file->readable || !uint32_arg(2, &length))
        return (uint64)-1;
    arg_uint64(1, &dst);
    if (dst >= TRAPFRAME || length > TRAPFRAME - dst)
        return (uint64)-1;
    inode_lock(file->ip);
    uint32 result = (uint32)-1;
    if (file->ip->disk_info.type == INODE_TYPE_DIR)
        result = dentry_transmit(file->ip, dst, length, true);
    inode_unlock(file->ip);
    return negative_on_error(result);
}

uint64 sys_mkdir()
{
    char path[STR_MAXLEN + 1];
    if (arg_str(0, path, sizeof(path)) < 0)
        return (uint64)-1;
    inode_t *ip = path_create_inode(path, INODE_TYPE_DIR, INODE_MAJOR_DEFAULT, INODE_MINOR_DEFAULT);
    if (ip == NULL)
        return (uint64)-1;
    inode_put(ip);
    return 0;
}

uint64 sys_chdir()
{
    char path[STR_MAXLEN + 1];
    if (arg_str(0, path, sizeof(path)) < 0)
        return (uint64)-1;
    inode_t *ip = path_to_inode(path);
    if (ip == NULL)
        return (uint64)-1;
    inode_lock(ip);
    bool directory = ip->disk_info.type == INODE_TYPE_DIR && ip->disk_info.nlink > 0;
    inode_unlock(ip);
    if (!directory) {
        inode_put(ip);
        return (uint64)-1;
    }
    proc_t *p = myproc();
    inode_t *previous = p->cwd;
    p->cwd = ip;
    inode_put(previous);
    return 0;
}

uint64 sys_print_cwd()
{
    char *path = pmem_alloc(true);
    if (path == NULL)
        return (uint64)-1;
    proc_t *p = myproc();
    uint32 offset = inode_to_path(p->cwd, path, PGSIZE);
    uint64 result = (uint64)-1;
    if (offset < PGSIZE && p->open_file[1] != NULL) {
        uint32 length = (uint32)strlen(path + offset);
        if (file_write(p->open_file[1], length, (uint64)(path + offset), false) == length &&
            file_write(p->open_file[1], 1, (uint64)"\n", false) == 1)
            result = 0;
    }
    pmem_free((uint64)path, true);
    return result;
}

uint64 sys_link()
{
    char old[STR_MAXLEN + 1], new[STR_MAXLEN + 1];
    if (arg_str(0, old, sizeof(old)) < 0 || arg_str(1, new, sizeof(new)) < 0)
        return (uint64)-1;
    return negative_on_error(path_link(old, new));
}

uint64 sys_unlink()
{
    char path[STR_MAXLEN + 1];
    if (arg_str(0, path, sizeof(path)) < 0)
        return (uint64)-1;
    return negative_on_error(path_unlink(path));
}
