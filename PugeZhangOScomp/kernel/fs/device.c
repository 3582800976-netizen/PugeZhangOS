/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../lib/mod.h"
#include "../mem/mod.h"
#include "../proc/mod.h"
#include "../syscall/type.h"

static device_t device_table[N_DEVICE];

static uint32 device_stdin_read(uint32 len, uint64 dst, bool is_user_dst)
{
    return cons_read(len, dst, is_user_dst);
}

static uint32 device_stdout_write(uint32 len, uint64 src, bool is_user_src)
{
    return cons_write(len, src, is_user_src);
}

static uint32 device_stderr_write(uint32 len, uint64 src, bool is_user_src)
{
#ifndef LINUX_ABI
    // 保留课程控制台的提示。Linux 探针要求串口原样输出程序提供的字节。
    printf("ERROR: ");
#endif
    return cons_write(len, src, is_user_src);
}

static uint32 device_zero_read(uint32 len, uint64 dst, bool is_user_dst)
{
    static const char zero[64];
    proc_t *p = is_user_dst ? myproc() : NULL;

    if (dst == 0 || len > (uint64)-1 - dst || (is_user_dst && p == NULL))
        return 0;

    uint32 done = 0;
    while (done < len) {
        uint32 chunk = MIN(len - done, sizeof(zero));
        if (is_user_dst) {
            uint64 address = dst + done;
            if (address >= TRAPFRAME)
                break;
            // Keep one copyout within a single page so its byte count is exact.
            chunk = MIN(chunk, PGSIZE - address % PGSIZE);
            if (uvm_copyout(p->pgtbl, address, (uint64)zero, chunk) < 0)
                break;
        } else {
            memmove((void *)(dst + done), zero, chunk);
        }
        done += chunk;
    }
    return done;
}

static uint32 device_null_read(uint32 len, uint64 dst, bool is_user_dst)
{
    (void)len;
    (void)dst;
    (void)is_user_dst;
    return 0;
}

static uint32 device_null_write(uint32 len, uint64 src, bool is_user_src)
{
    (void)src;
    (void)is_user_src;
    return len;
}

static bool question_matches(const char *question, uint32 len, const char *expected)
{
    return len == (uint32)strlen(expected) && strncmp(question, expected, len) == 0;
}

static uint32 device_gpt0_write(uint32 len, uint64 src, bool is_user_src)
{
    char question[STR_MAXLEN + 1];
    proc_t *p = myproc();
    if (len > STR_MAXLEN || src == 0)
        return 0;
    if (is_user_src) {
        if (p == NULL || uvm_copyin(p->pgtbl, (uint64)question, src, len) < 0)
            return 0;
    } else {
        memmove(question, (const void *)src, len);
    }
    question[len] = '\0';

    if (question_matches(question, len, "Hello")) {
        printf("Hi, I am gpt0!\n");
    } else if (question_matches(question, len, "Guess who I am") && p != NULL) {
        printf("Your procid is %d and name is %s.\n", p->pid, p->name);
    } else if (question_matches(question, len, "How many free memory left")) {
        uint32 kernel_free_pages, user_free_pages;
        pmem_stat(&kernel_free_pages, &user_free_pages);
        printf("We have %d free pages in kernel space, %d free pages in user space!\n",
               (int)kernel_free_pages, (int)user_free_pages);
    } else if (question_matches(question, len, "Good job")) {
        printf("Thanks for your kind words!\n");
    } else {
        printf("Sorry, I can not understand it.\n");
    }
    return len;
}

static void device_register(uint16 major, const char *name,
                            uint32 (*read)(uint32, uint64, bool),
                            uint32 (*write)(uint32, uint64, bool))
{
    const uint32 length = (uint32)strlen(name);
    assert(major < N_DEVICE && length < MAXLEN_FILENAME, "device_register: invalid device");
    memmove(device_table[major].name, name, length + 1);
    device_table[major].read = read;
    device_table[major].write = write;

    char path[sizeof("/dev/") + MAXLEN_FILENAME] = "/dev/";
    memmove(path + sizeof("/dev/") - 1, name, length + 1);
    inode_t *ip = path_to_inode(path);
    if (ip == NULL)
        ip = path_create_inode(path, INODE_TYPE_DIVICE, major, INODE_MINOR_DEFAULT);
    assert(ip != NULL, "device_register: cannot create device inode");
    inode_lock(ip);
    assert(ip->disk_info.type == INODE_TYPE_DIVICE && ip->disk_info.major == major &&
           ip->disk_info.minor == INODE_MINOR_DEFAULT, "device_register: wrong device inode");
    inode_unlock(ip);
    inode_put(ip);
}

void device_init(void)
{
    inode_t *dev = path_to_inode("/dev");
    if (dev == NULL)
        dev = path_create_inode("/dev", INODE_TYPE_DIR, INODE_MAJOR_DEFAULT, INODE_MINOR_DEFAULT);
    assert(dev != NULL, "device_init: cannot create /dev");
    inode_lock(dev);
    assert(dev->disk_info.type == INODE_TYPE_DIR, "device_init: /dev is not a directory");
    inode_unlock(dev);
    inode_put(dev);

    device_register(INODE_MAJOR_STDIN, "stdin", device_stdin_read, NULL);
    device_register(INODE_MAJOR_STDOUT, "stdout", NULL, device_stdout_write);
    device_register(INODE_MAJOR_STDERR, "stderr", NULL, device_stderr_write);
    device_register(INODE_MAJOR_ZERO, "zero", device_zero_read, NULL);
    device_register(INODE_MAJOR_NULL, "null", device_null_read, device_null_write);
    device_register(INODE_MAJOR_GPT0, "gpt0", NULL, device_gpt0_write);
}

bool device_open_check(uint16 major, uint32 open_mode)
{
    const uint32 access = FILE_OPEN_READ | FILE_OPEN_WRITE;
    if (major >= N_DEVICE || !device_table[major].name[0] || !(open_mode & access) ||
        (open_mode & ~(access | FILE_OPEN_CREATE)))
        return false;
    if ((open_mode & FILE_OPEN_READ) && device_table[major].read == NULL)
        return false;
    if ((open_mode & FILE_OPEN_WRITE) && device_table[major].write == NULL)
        return false;
    return true;
}

uint32 device_read_data(uint16 major, uint32 len, uint64 dst, bool is_user_dst)
{
    if (major >= N_DEVICE || device_table[major].read == NULL || len == 0 || dst == 0)
        return 0;
    return device_table[major].read(len, dst, is_user_dst);
}

uint32 device_write_data(uint16 major, uint32 len, uint64 src, bool is_user_src)
{
    if (major >= N_DEVICE || device_table[major].write == NULL || len == 0 || src == 0)
        return 0;
    return device_table[major].write(len, src, is_user_src);
}
