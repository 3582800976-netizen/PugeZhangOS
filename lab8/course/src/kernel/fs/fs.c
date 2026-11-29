#include "mod.h"
#include "../lib/mod.h"

super_block_t sb;

_Static_assert(sizeof(inode_disk_t) == 64, "inode disk format");
_Static_assert(sizeof(dentry_t) == 64, "directory entry disk format");

bool fs_valid_block(uint32 block_num)
{
    // 读到超级块前，只允许读取它。此后布局由 fs_init 一次性建立。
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

// 磁盘 I/O 可以睡眠，在第一个进程中调用一次。
void fs_init(void)
{
    buffer_init();
    buffer_t *buf = buffer_get(FS_SB_BLOCK);
    assert(buf != NULL, "fs_init: cannot read superblock");
    super_block_t disk_sb;
    memmove(&disk_sb, buf->data, sizeof(disk_sb));
    buffer_put(buf);
    assert(valid_layout(&disk_sb), "fs_init: invalid superblock layout");
#ifndef VISIONFIVE2
    assert(disk_sb.total_blocks <= virtio_disk_blocks(),
           "fs_init: disk smaller than superblock");
#endif
    sb = disk_sb;
    sb_print();
    inode_init();

    inode_t *root = inode_get(ROOT_INODE);
    assert(root != NULL, "fs_init: cannot load root inode");
    inode_lock(root);
    assert(root->disk_info.type == INODE_TYPE_DIR && root->disk_info.nlink > 0 &&
           root->disk_info.size <= BLOCK_SIZE && root->disk_info.size % sizeof(dentry_t) == 0 &&
           root->disk_info.index[0] >= sb.data_firstblock && fs_valid_block(root->disk_info.index[0]),
           "fs_init: invalid root inode (use a Lab 8 image)");
    printf("[lab8] root ready\n");
    dentry_print(root);
    inode_unlock(root);
    inode_put(root);
}
