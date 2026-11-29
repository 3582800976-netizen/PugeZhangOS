#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "mkfs.h"

enum {
    UPPER_INODE = ROOT_INODE_NUM + 1,
    LOWER_INODE = ROOT_INODE_NUM + 2,
    SEED_INODES = 3,
    ALPHABET_LENGTH = 26,
    UPPER_SIZE = ALPHABET_LENGTH * 200,
    LOWER_SIZE = ALPHABET_LENGTH * 500,
    SEED_DATA_BLOCKS = 1 + COUNT_BLOCKS(UPPER_SIZE, BLOCK_SIZE)
                        + COUNT_BLOCKS(LOWER_SIZE, BLOCK_SIZE),
};

_Static_assert(sizeof(super_block_t) == 12 * sizeof(uint32_t), "invalid superblock layout");
_Static_assert(sizeof(inode_disk_t) == 64, "invalid inode layout");
_Static_assert(sizeof(dentry_t) == 64, "invalid directory entry layout");
_Static_assert(sizeof(off_t) >= 8, "disk images require 64-bit offsets");
_Static_assert(SEED_INODES <= BIT_PER_BYTE && SEED_DATA_BLOCKS <= BIT_PER_BYTE,
               "seed allocation marks must fit in one byte");
_Static_assert(COUNT_BLOCKS(LOWER_SIZE, BLOCK_SIZE) <= INODE_INDEX_1,
               "seed files must fit within the direct blocks");

static uint16_t little_endian16(uint16_t value)
{
    uint16_t encoded;
    uint8_t *bytes = (uint8_t *)&encoded;
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    return encoded;
}

static uint32_t little_endian32(uint32_t value)
{
    uint32_t encoded;
    uint8_t *bytes = (uint8_t *)&encoded;
    for (unsigned i = 0; i < sizeof(encoded); i++)
        bytes[i] = (uint8_t)(value >> (i * 8));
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

// ftruncate leaves unallocated pages zeroed. Write only the populated bytes.
static int write_block_payload(int fd, uint32_t block, const void *data, size_t size)
{
    const uint8_t *bytes = data;
    off_t offset = (off_t)block * BLOCK_SIZE;
    while (size > 0) {
        ssize_t written = pwrite(fd, bytes, size, offset);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0) {
            if (written == 0)
                errno = EIO;
            return -1;
        }
        bytes += written;
        size -= (size_t)written;
        offset += written;
    }
    return 0;
}

static int write_superblock(int fd, const super_block_t *sb)
{
    const uint32_t words[] = {
        little_endian32(sb->magic_num), little_endian32(sb->block_size),
        little_endian32(sb->total_blocks), little_endian32(sb->total_inodes),
        little_endian32(sb->inode_bitmap_firstblock), little_endian32(sb->inode_bitmap_blocks),
        little_endian32(sb->inode_firstblock), little_endian32(sb->inode_blocks),
        little_endian32(sb->data_bitmap_firstblock), little_endian32(sb->data_bitmap_blocks),
        little_endian32(sb->data_firstblock), little_endian32(sb->data_blocks),
    };
    return write_block_payload(fd, 0, words, sizeof(words));
}

static inode_disk_t make_inode(uint16_t type, uint32_t size)
{
    return (inode_disk_t){
        .type = little_endian16(type),
        .major = little_endian16(INODE_MAJOR_DEFAULT),
        .minor = little_endian16(INODE_MINOR_DEFAULT),
        .nlink = little_endian16(1),
        .size = little_endian32(size),
    };
}

static int write_alphabet(int fd, inode_disk_t *inode, uint32_t *next_block,
                          uint32_t length, char first)
{
    char bytes[BLOCK_SIZE];
    for (uint32_t offset = 0; offset < length; offset += BLOCK_SIZE) {
        uint32_t count = length - offset;
        if (count > BLOCK_SIZE)
            count = BLOCK_SIZE;
        for (uint32_t i = 0; i < count; i++)
            bytes[i] = (char)(first + (offset + i) % ALPHABET_LENGTH);
        uint32_t block = (*next_block)++;
        inode->index[offset / BLOCK_SIZE] = little_endian32(block);
        if (write_block_payload(fd, block, bytes, count) < 0)
            return -1;
    }
    return 0;
}

static int write_seed_files(int fd, const super_block_t *sb)
{
    const dentry_t root_entries[] = {
        {.name = ".", .inode_num = little_endian32(ROOT_INODE_NUM)},
        {.name = "..", .inode_num = little_endian32(ROOT_INODE_NUM)},
        {.name = "ABCD.txt", .inode_num = little_endian32(UPPER_INODE)},
        {.name = "abcd.txt", .inode_num = little_endian32(LOWER_INODE)},
    };
    inode_disk_t inodes[SEED_INODES] = {
        [ROOT_INODE_NUM] = make_inode(INODE_TYPE_DIR, sizeof(root_entries)),
        [UPPER_INODE] = make_inode(INODE_TYPE_DATA, UPPER_SIZE),
        [LOWER_INODE] = make_inode(INODE_TYPE_DATA, LOWER_SIZE),
    };
    uint32_t root_block = sb->data_firstblock;
    uint32_t next_block = root_block + 1;
    inodes[ROOT_INODE_NUM].index[0] = little_endian32(root_block);

    if (write_block_payload(fd, root_block, root_entries, sizeof(root_entries)) < 0 ||
        write_alphabet(fd, &inodes[UPPER_INODE], &next_block, UPPER_SIZE, 'A') < 0 ||
        write_alphabet(fd, &inodes[LOWER_INODE], &next_block, LOWER_SIZE, 'a') < 0)
        return -1;

    const uint8_t inode_bits = (1u << SEED_INODES) - 1;
    const uint8_t data_bits = (1u << SEED_DATA_BLOCKS) - 1;
    if (write_block_payload(fd, sb->inode_firstblock, inodes, sizeof(inodes)) < 0 ||
        write_block_payload(fd, sb->inode_bitmap_firstblock, &inode_bits, sizeof(inode_bits)) < 0 ||
        write_block_payload(fd, sb->data_bitmap_firstblock, &data_bits, sizeof(data_bits)) < 0)
        return -1;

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
    off_t disk_size = (off_t)sb.total_blocks * sb.block_size;
    int result = EXIT_FAILURE;
    if (ftruncate(fd, disk_size) < 0 || write_superblock(fd, &sb) < 0 ||
        write_seed_files(fd, &sb) < 0 || fsync(fd) < 0) {
        perror(temporary);
        close(fd);
    } else if (close(fd) < 0) {
        perror(temporary);
    } else if (link(temporary, path) < 0) {
        // Publish the complete image without replacing an existing file.
        perror(path);
    } else {
        printf("created %s (%" PRIu32 " blocks of %" PRIu32 " bytes) with Lab 8 seed files\n",
               path, sb.total_blocks, sb.block_size);
        result = EXIT_SUCCESS;
    }
    unlink(temporary);
    free(temporary);
    return result;
}
