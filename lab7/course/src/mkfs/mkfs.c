#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "mkfs.h"

_Static_assert(sizeof(super_block_t) == 12 * sizeof(uint32_t), "invalid superblock layout");
_Static_assert(sizeof(inode_disk_t) == 64, "invalid inode layout");
_Static_assert(sizeof(off_t) >= 8, "disk images require 64-bit offsets");

static uint32_t little_endian(uint32_t value)
{
    uint32_t encoded;
    unsigned char *bytes = (unsigned char *)&encoded;
    for (int shift = 0; shift < 4; shift++)
        bytes[shift] = (unsigned char)(value >> (shift * 8));
    return encoded;
}

static super_block_t make_superblock(void)
{
    super_block_t sb;
    sb.magic_num = FS_MAGIC;
    sb.block_size = BLOCK_SIZE;
    sb.total_inodes = N_INODE;
    sb.inode_bitmap_firstblock = 1;
    sb.inode_bitmap_blocks = COUNT_BLOCKS(N_INODE, BIT_PER_BLOCK);
    sb.inode_firstblock = sb.inode_bitmap_firstblock + sb.inode_bitmap_blocks;
    sb.inode_blocks = COUNT_BLOCKS(N_INODE, INODE_PER_BLOCK);
    sb.data_bitmap_firstblock = sb.inode_firstblock + sb.inode_blocks;
    sb.data_bitmap_blocks = COUNT_BLOCKS(N_DATA_BLOCK, BIT_PER_BLOCK);
    sb.data_firstblock = sb.data_bitmap_firstblock + sb.data_bitmap_blocks;
    sb.data_blocks = N_DATA_BLOCK;
    sb.total_blocks = sb.data_firstblock + sb.data_blocks;
    return sb;
}

static int write_superblock(int fd, const super_block_t *sb)
{
    const uint32_t words[] = {
        little_endian(sb->magic_num), little_endian(sb->block_size),
        little_endian(sb->total_blocks), little_endian(sb->total_inodes),
        little_endian(sb->inode_bitmap_firstblock), little_endian(sb->inode_bitmap_blocks),
        little_endian(sb->inode_firstblock), little_endian(sb->inode_blocks),
        little_endian(sb->data_bitmap_firstblock), little_endian(sb->data_bitmap_blocks),
        little_endian(sb->data_firstblock), little_endian(sb->data_blocks),
    };
    const unsigned char *bytes = (const unsigned char *)words;
    size_t remaining = sizeof(words);
    while (remaining > 0) {
        ssize_t written = write(fd, bytes, remaining);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0) {
            if (written == 0)
                errno = EIO;
            return -1;
        }
        bytes += written;
        remaining -= (size_t)written;
    }
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc != 2 || argv[1][0] == '\0') {
        fprintf(stderr, "usage: %s <new disk.img>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *path = argv[1];
    const char suffix[] = ".tmp.XXXXXX";
    size_t size = strlen(path) + sizeof(suffix);
    char *temporary = malloc(size);
    if (temporary == NULL) {
        perror("malloc");
        return EXIT_FAILURE;
    }
    snprintf(temporary, size, "%s%s", path, suffix);
    int fd = mkstemp(temporary);
    if (fd < 0) {
        perror(temporary);
        free(temporary);
        return EXIT_FAILURE;
    }

    super_block_t sb = make_superblock();
    // 扩展后的空白区域读出来为零，仅超级块需要实际写入。
    off_t disk_size = (off_t)sb.total_blocks * sb.block_size;
    int result = EXIT_FAILURE;
    if (ftruncate(fd, disk_size) < 0 || write_superblock(fd, &sb) < 0) {
        perror(temporary);
        close(fd);
    } else if (close(fd) < 0) {
        perror(temporary);
    } else if (link(temporary, path) < 0) {
        // 同目录内一次发布完整映像，且不覆盖已有文件。
        perror(path);
    } else {
        printf("created %s (%u blocks of %u bytes)\n", path, sb.total_blocks, sb.block_size);
        result = EXIT_SUCCESS;
    }
    unlink(temporary);
    free(temporary);
    return result;
}
