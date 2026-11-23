#include "mod.h"
#include "../proc/method.h"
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
    if (requested < USER_BASE + PGSIZE || requested > MMAP_BEGIN)
        return (uint64)-1;
    uint64 delta = requested > p->heap_top ? requested - p->heap_top : p->heap_top - requested;
    if (delta > 0xffffffffULL)
        return (uint64)-1;
    uint64 result = requested > p->heap_top
        ? uvm_heap_grow(p->pgtbl, p->heap_top, (uint32)delta)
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

/*
    打印一个字符串
    char *str
    成功返回0
*/
uint64 sys_print_str()
{
    char buffer[STR_MAXLEN + 1];
    if (arg_str(0, buffer, sizeof(buffer)) < 0)
        return (uint64)-1;
    printf("%s", buffer);
    return 0;
}

/*
    打印一个32位整数
    int num
    成功返回0
*/
uint64 sys_print_int()
{
    uint32 value;
    arg_uint32(0, &value);
    printf("%d", (int32)value);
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

// 原始块接口只开放给 Lab 7 的数据区测试，避免覆盖超级块和位图。
static bool data_block_number(uint64 number)
{
    return number >= sb.data_firstblock && number < sb.total_blocks;
}

uint64 sys_alloc_block()
{
    uint32 block_num = bitmap_alloc_block();
    return block_num == BLOCK_NUM_UNUSED ? (uint64)-1 : block_num;
}

uint64 sys_free_block()
{
    uint64 block_num;
    arg_uint64(0, &block_num);
    if (!data_block_number(block_num))
        return (uint64)-1;
    return bitmap_free_block((uint32)block_num) ? 0 : (uint64)-1;
}

uint64 sys_alloc_inode()
{
    uint32 inode_num = bitmap_alloc_inode();
    return inode_num == (uint32)-1 ? (uint64)-1 : inode_num;
}

uint64 sys_free_inode()
{
    uint64 inode_num;
    arg_uint64(0, &inode_num);
    if (inode_num >= sb.total_inodes)
        return (uint64)-1;
    return bitmap_free_inode((uint32)inode_num) ? 0 : (uint64)-1;
}

uint64 sys_show_bitmap()
{
    uint64 choice;
    arg_uint64(0, &choice);
    if (choice > 1)
        return (uint64)-1;
    return bitmap_print(choice == 0) ? 0 : (uint64)-1;
}

// 用户持有不透明句柄和缓存引用；睡眠锁只在单次内核操作期间持有。
uint64 sys_get_block()
{
    uint64 block_num;
    arg_uint64(0, &block_num);
    proc_t *p = myproc();
    if (!data_block_number(block_num) || p->next_buffer_handle >= 0xffffffffULL)
        return (uint64)-1;

    for (int i = 0; i < N_BUFFER_HANDLES; i++) {
        if (p->buffer_handles[i].buf != NULL)
            continue;
        buffer_t *buf = buffer_get((uint32)block_num);
        if (buf == NULL)
            return (uint64)-1;

        // 进程号和递增序列共同避免别的进程或旧句柄碰到本进程的有效项。
        uint64 id = ((uint64)p->pid << 32) | ++p->next_buffer_handle;
        p->buffer_handles[i].buf = buf;
        p->buffer_handles[i].id = id;
        sleeplock_release(&buf->slk);
        return id;
    }
    return (uint64)-1;
}

static int buffer_handle_slot(const proc_t *p, uint64 id)
{
    for (int i = 0; i < N_BUFFER_HANDLES; i++) {
        if (p->buffer_handles[i].buf != NULL && p->buffer_handles[i].id == id)
            return i;
    }
    return -1;
}

static void drop_buffer_handle(proc_t *p, int slot)
{
    buffer_t *buf = p->buffer_handles[slot].buf;
    p->buffer_handles[slot].buf = NULL;
    p->buffer_handles[slot].id = 0;
    sleeplock_acquire(&buf->slk);
    buffer_put(buf);
}

uint64 sys_put_block()
{
    uint64 id;
    arg_uint64(0, &id);
    proc_t *p = myproc();
    int slot = buffer_handle_slot(p, id);
    if (slot < 0)
        return (uint64)-1;
    drop_buffer_handle(p, slot);
    return 0;
}

void syscall_release_buffers(void)
{
    proc_t *p = myproc();
    for (int i = 0; i < N_BUFFER_HANDLES; i++) {
        if (p->buffer_handles[i].buf != NULL)
            drop_buffer_handle(p, i);
    }
}

// 预检整块会覆盖的页，避免跨页失败时 uvm_copyout 已经修改前半段。
static bool block_destination_writable(pgtbl_t pgtbl, uint64 address)
{
    if (pgtbl == NULL || address > TRAPFRAME - BLOCK_SIZE)
        return false;
    const uint64 required = PTE_V | PTE_U | PTE_R | PTE_W;
    uint64 end = address + BLOCK_SIZE;
    for (uint64 va = ALIGN_DOWN(address, PGSIZE); va < end; va += PGSIZE) {
        pte_t *pte = vm_getpte(pgtbl, va, false);
        if (pte == NULL || (*pte & required) != required)
            return false;
    }
    return true;
}

uint64 sys_read_block()
{
    uint64 id, address;
    arg_uint64(0, &id);
    arg_uint64(1, &address);
    proc_t *p = myproc();
    int slot = buffer_handle_slot(p, id);
    if (slot < 0 || !block_destination_writable(p->pgtbl, address))
        return (uint64)-1;

    buffer_t *buf = p->buffer_handles[slot].buf;
    sleeplock_acquire(&buf->slk);
    int result = uvm_copyout(p->pgtbl, address, (uint64)buf->data, BLOCK_SIZE);
    sleeplock_release(&buf->slk);
    return (uint64)(int64)result;
}

uint64 sys_write_block()
{
    uint64 id, address;
    arg_uint64(0, &id);
    arg_uint64(1, &address);
    proc_t *p = myproc();
    int slot = buffer_handle_slot(p, id);
    if (slot < 0)
        return (uint64)-1;

    // 用户缓冲可能跨页。先复制到临时页，确保后半页非法时缓存也保持原样。
    void *page = pmem_alloc(true);
    if (page == NULL)
        return (uint64)-1;
    if (uvm_copyin(p->pgtbl, (uint64)page, address, BLOCK_SIZE) < 0) {
        pmem_free((uint64)page, true);
        return (uint64)-1;
    }

    buffer_t *buf = p->buffer_handles[slot].buf;
    sleeplock_acquire(&buf->slk);
    memmove(buf->data, page, BLOCK_SIZE);
    pmem_free((uint64)page, true);
    buffer_write(buf);
    sleeplock_release(&buf->slk);
    return 0;
}

uint64 sys_show_buffer()
{
    buffer_print_info();
    return 0;
}

uint64 sys_flush_buffer()
{
    uint64 count;
    arg_uint64(0, &count);
    if (count > 0xffffffffULL)
        return (uint64)-1;
    buffer_freemem((uint32)count);
    return 0;
}
