/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../lib/mod.h"
#include "../mem/mod.h"

super_block_t sb;
static file_t file_table[N_FILE];
static spinlock_t lk_file_table;

_Static_assert(sizeof(inode_disk_t) == 64, "inode disk format");
_Static_assert(sizeof(dentry_t) == 64, "directory entry disk format");
_Static_assert(sizeof(file_stat_t) == 16, "user file stat format");

void file_init(void)
{
    spinlock_init(&lk_file_table, "file table");
    for (int i = 0; i < N_FILE; i++)
        sleeplock_init(&file_table[i].lock, "file position");
}

file_t *file_alloc(void)
{
    spinlock_acquire(&lk_file_table);
    for (int i = 0; i < N_FILE; i++) {
        file_t *file = &file_table[i];
        if (file->ref == 0) {
            file->ref = 1;
            file->ip = NULL;
            file->readable = file->writbale = false;
            file->offset = 0;
            spinlock_release(&lk_file_table);
            return file;
        }
    }
    spinlock_release(&lk_file_table);
    return NULL;
}

file_t *file_open(char *path, uint32 open_mode)
{
    const uint32 access = FILE_OPEN_READ | FILE_OPEN_WRITE;
    if (path == NULL || !(open_mode & access) || (open_mode & ~(access | FILE_OPEN_CREATE)))
        return NULL;

    file_t *file = file_alloc();
    if (file == NULL)
        return NULL;

    inode_t *ip = path_to_inode(path);
    if (ip == NULL && (open_mode & FILE_OPEN_CREATE)) {
        ip = path_create_inode(path, INODE_TYPE_DATA, INODE_MAJOR_DEFAULT, INODE_MINOR_DEFAULT);
        if (ip == NULL)
            ip = path_to_inode(path); // Another process may have created it first.
    }
    if (ip == NULL) {
        file_close(file);
        return NULL;
    }

    inode_lock(ip);
    bool allowed = ip->disk_info.type == INODE_TYPE_DATA;
    if (ip->disk_info.type == INODE_TYPE_DIR)
        allowed = !(open_mode & FILE_OPEN_WRITE);
    else if (ip->disk_info.type == INODE_TYPE_DIVICE)
        allowed = device_open_check(ip->disk_info.major, open_mode);
    inode_unlock(ip);
    if (!allowed) {
        inode_put(ip);
        file_close(file);
        return NULL;
    }

    file->readable = (open_mode & FILE_OPEN_READ) != 0;
    file->writbale = (open_mode & FILE_OPEN_WRITE) != 0;
    file->ip = ip;
    return file;
}

void file_close(file_t *file)
{
    if (file == NULL)
        return;

    inode_t *ip = NULL;
    spinlock_acquire(&lk_file_table);
    assert(file->ref != 0, "file_close: no reference");
    if (--file->ref == 0) {
        ip = file->ip;
        file->ip = NULL;
    }
    spinlock_release(&lk_file_table);
    if (ip != NULL)
        inode_put(ip);
}

file_t *file_dup(file_t *file)
{
    if (file == NULL)
        return NULL;
    spinlock_acquire(&lk_file_table);
    assert(file->ref != 0 && file->ref != (uint32)-1, "file_dup: invalid reference");
    file->ref++;
    spinlock_release(&lk_file_table);
    return file;
}

uint32 file_read(file_t *file, uint32 len, uint64 dst, bool is_user_dst)
{
    if (file == NULL || file->ip == NULL || !file->readable)
        return 0;
    if (len == 0 || dst == 0)
        return 0;

    inode_t *ip = file->ip;
    sleeplock_acquire(&file->lock);
    inode_lock(ip);
    uint32 count = 0;
    switch (ip->disk_info.type) {
    case INODE_TYPE_DATA:
        count = inode_read_data(ip, file->offset, len, (void *)dst, is_user_dst);
        file->offset += count;
        break;
    case INODE_TYPE_DIR:
        // Enumerating a directory always starts at its first live slot.
        count = dentry_transmit(ip, dst, len, is_user_dst);
        break;
    case INODE_TYPE_DIVICE: {
        uint16 major = ip->disk_info.major;
        // Console reads can sleep until a line arrives.
        inode_unlock(ip);
        count = device_read_data(major, len, dst, is_user_dst);
        sleeplock_release(&file->lock);
        return count;
    }
    default:
        break;
    }
    inode_unlock(ip);
    sleeplock_release(&file->lock);
    return count;
}

uint32 file_write(file_t *file, uint32 len, uint64 src, bool is_user_src)
{
    if (file == NULL || file->ip == NULL || !file->writbale || len == 0 || src == 0)
        return 0;

    inode_t *ip = file->ip;
    sleeplock_acquire(&file->lock);
    inode_lock(ip);
    uint32 count = 0;
    switch (ip->disk_info.type) {
    case INODE_TYPE_DATA:
        count = inode_write_data(ip, file->offset, len, (void *)src, is_user_src);
        file->offset += count;
        break;
    case INODE_TYPE_DIVICE: {
        uint16 major = ip->disk_info.major;
        inode_unlock(ip);
        count = device_write_data(major, len, src, is_user_src);
        sleeplock_release(&file->lock);
        return count;
    }
    default:
        break;
    }
    inode_unlock(ip);
    sleeplock_release(&file->lock);
    return count;
}

uint32 file_lseek(file_t *file, uint32 lseek_offset, uint32 lseek_flag)
{
    if (file == NULL || file->ip == NULL || lseek_flag > FILE_LSEEK_SUB)
        return (uint32)-1;

    inode_t *ip = file->ip;
    sleeplock_acquire(&file->lock);
    inode_lock(ip);
    uint32 result = (uint32)-1;
    if (ip->disk_info.type == INODE_TYPE_DATA) {
        // Keep the offset within the file. Use 64 bits for addition.
        uint64 next = lseek_offset;
        if (lseek_flag == FILE_LSEEK_ADD)
            next = (uint64)file->offset + lseek_offset;
        else if (lseek_flag == FILE_LSEEK_SUB)
            next = lseek_offset >= file->offset ? 0 : file->offset - lseek_offset;
        result = file->offset = (uint32)MIN(next, ip->disk_info.size);
    }
    inode_unlock(ip);
    sleeplock_release(&file->lock);
    return result;
}

uint32 file_get_stat(file_t *file, uint64 user_dst)
{
    proc_t *p = myproc();
    if (p == NULL || file == NULL || file->ip == NULL || user_dst == 0)
        return (uint32)-1;

    inode_t *ip = file->ip;
    sleeplock_acquire(&file->lock);
    inode_lock(ip);
    file_stat_t stat = {
        .type = ip->disk_info.type,
        .nlink = ip->disk_info.nlink,
        .size = ip->disk_info.size,
        .inode_num = ip->inode_num,
        .offset = file->offset,
    };
    inode_unlock(ip);
    sleeplock_release(&file->lock);
    return uvm_copyout(p->pgtbl, user_dst, (uint64)&stat, sizeof(stat)) == 0 ? 0 : (uint32)-1;
}

bool fs_valid_block(uint32 block_num)
{
    return sb.total_blocks == 0 ? block_num == FS_SB_BLOCK : block_num < sb.total_blocks;
}

static bool valid_layout(const super_block_t *disk_sb)
{
    if (disk_sb->magic_num != FS_MAGIC || disk_sb->block_size != BLOCK_SIZE ||
        disk_sb->total_inodes == 0 || disk_sb->data_blocks == 0)
        return false;

    uint32 inode_bitmap_blocks = (disk_sb->total_inodes - 1) / BIT_PER_BLOCK + 1;
    uint32 inode_blocks = (disk_sb->total_inodes - 1) / INODE_PER_BLOCK + 1;
    uint32 data_bitmap_blocks = (disk_sb->data_blocks - 1) / BIT_PER_BLOCK + 1;
    uint64 inode_start = 1ULL + inode_bitmap_blocks;
    uint64 data_bitmap_start = inode_start + inode_blocks;
    uint64 data_start = data_bitmap_start + data_bitmap_blocks;
    return disk_sb->inode_bitmap_firstblock == 1 &&
           disk_sb->inode_bitmap_blocks == inode_bitmap_blocks &&
           disk_sb->inode_firstblock == inode_start &&
           disk_sb->inode_blocks == inode_blocks &&
           disk_sb->data_bitmap_firstblock == data_bitmap_start &&
           disk_sb->data_bitmap_blocks == data_bitmap_blocks &&
           disk_sb->data_firstblock == data_start &&
           disk_sb->total_blocks == data_start + disk_sb->data_blocks;
}

static void sb_print(void)
{
    printf("\ndisk layout information:\n");
    printf("1. super block:  block[0]\n");
    printf("2. inode bitmap: block[%d - %d]\n", (int)sb.inode_bitmap_firstblock,
           (int)(sb.inode_bitmap_firstblock + sb.inode_bitmap_blocks - 1));
    printf("3. inode region: block[%d - %d]\n", (int)sb.inode_firstblock,
           (int)(sb.inode_firstblock + sb.inode_blocks - 1));
    printf("4. data bitmap:  block[%d - %d]\n", (int)sb.data_bitmap_firstblock,
           (int)(sb.data_bitmap_firstblock + sb.data_bitmap_blocks - 1));
    printf("5. data region:  block[%d - %d]\n", (int)sb.data_firstblock,
           (int)(sb.data_firstblock + sb.data_blocks - 1));
    printf("block size = %d Byte, total size = %d MB, total inode = %d\n\n",
           (int)sb.block_size, (int)((uint64)sb.total_blocks * sb.block_size / 1024 / 1024),
           (int)sb.total_inodes);
}

// Disk I/O can sleep. The first process calls this before opening its stdio.
void fs_init(void)
{
    buffer_init();
    buffer_t *buf = buffer_get(FS_SB_BLOCK);
    assert(buf != NULL, "fs_init: cannot read superblock");
    super_block_t disk_sb;
    memmove(&disk_sb, buf->data, sizeof(disk_sb));
    buffer_put(buf);
    assert(valid_layout(&disk_sb), "fs_init: invalid superblock layout");
#ifdef RAM_DISK
    assert(disk_sb.total_blocks <= ram_disk_blocks(), "fs_init: RAM disk smaller than superblock");
#else
    assert(disk_sb.total_blocks <= virtio_disk_blocks(), "fs_init: disk smaller than superblock");
#endif
    memmove(&sb, &disk_sb, sizeof(sb));
    sb_print();

    inode_init();
    file_init();
    namespace_init();

    inode_t *root = inode_get(ROOT_INODE);
    assert(root != NULL, "fs_init: cannot load root inode");
    inode_lock(root);
    assert(root->disk_info.type == INODE_TYPE_DIR && root->disk_info.nlink > 0 &&
           root->disk_info.size <= BLOCK_SIZE && root->disk_info.size % sizeof(dentry_t) == 0 &&
           root->disk_info.index[0] >= sb.data_firstblock &&
           fs_valid_block(root->disk_info.index[0]) &&
           dentry_search(root, ".") == ROOT_INODE && dentry_search(root, "..") == ROOT_INODE,
           "fs_init: invalid root inode (use a Lab 9 image)");
    inode_unlock(root);
    inode_put(root);

    device_init();
    printf("[lab9] filesystem ready\n");
}
