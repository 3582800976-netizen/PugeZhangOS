/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "mkfs.h"

#define INDEX_PER_BLOCK (BLOCK_SIZE / sizeof(uint32_t))

_Static_assert(sizeof(super_block_t) == 12 * sizeof(uint32_t), "invalid superblock layout");
_Static_assert(sizeof(inode_disk_t) == 64, "invalid inode layout");
_Static_assert(sizeof(dentry_t) == 64, "invalid directory entry layout");
_Static_assert(sizeof(off_t) >= 8, "disk images require 64-bit offsets");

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

static int write_at(int fd, off_t offset, const void *data, size_t size)
{
    const uint8_t *bytes = data;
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

// ftruncate leaves unallocated blocks zeroed. Write only the initialized bytes.
static int write_block_payload(int fd, uint32_t block, const void *data, size_t size)
{
    return write_at(fd, (off_t)block * BLOCK_SIZE, data, size);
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

static int read_exact(int input, void *data, size_t size)
{
    uint8_t *bytes = data;
    while (size != 0) {
        ssize_t count = read(input, bytes, size);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0) {
            if (count == 0)
                errno = EIO;
            return -1;
        }
        bytes += count;
        size -= (size_t)count;
    }
    return 0;
}

static uint64_t index_capacity(unsigned depth)
{
    uint64_t capacity = BLOCK_SIZE;
    for (unsigned level = 0; level < depth; level++)
        capacity *= INDEX_PER_BLOCK;
    return capacity;
}

// Fill one data block or an indirect subtree, allocating consecutive blocks for the image.
static int write_subtree(int fd, int input, uint64_t size, unsigned depth,
                         uint32_t *next_block, uint32_t limit, uint32_t *encoded)
{
    if (*next_block == limit) {
        errno = ENOSPC;
        return -1;
    }
    uint32_t block = (*next_block)++;
    *encoded = little_endian32(block);
    if (depth == 0) {
        uint8_t bytes[BLOCK_SIZE];
        if (read_exact(input, bytes, (size_t)size) < 0)
            return -1;
        return write_block_payload(fd, block, bytes, (size_t)size);
    }

    uint32_t children[INDEX_PER_BLOCK] = {0};
    uint64_t capacity = index_capacity(depth - 1);
    for (size_t i = 0; size != 0; i++) {
        uint64_t count = size < capacity ? size : capacity;
        if (write_subtree(fd, input, count, depth - 1, next_block, limit, &children[i]) < 0)
            return -1;
        size -= count;
    }
    return write_block_payload(fd, block, children, sizeof(children));
}

static int copy_executable(int fd, const char *path, inode_disk_t *inode,
                           uint32_t *next_block, uint32_t limit)
{
    int input = open(path, O_RDONLY);
    if (input < 0)
        return -1;
    struct stat info;
    int saved;
    if (fstat(input, &info) < 0)
        goto fail;
    if (!S_ISREG(info.st_mode) || info.st_size < 0 || (uint64_t)info.st_size > UINT32_MAX) {
        errno = EINVAL;
        goto fail;
    }
    *inode = make_inode(INODE_TYPE_DATA, (uint32_t)info.st_size);
    uint64_t remaining = (uint64_t)info.st_size;
    for (unsigned i = 0; i < INODE_INDEX_3 && remaining != 0; i++) {
        unsigned depth = i < INODE_INDEX_1 ? 0 : i < INODE_INDEX_2 ? 1 : 2;
        uint64_t capacity = index_capacity(depth);
        uint64_t count = remaining < capacity ? remaining : capacity;
        if (write_subtree(fd, input, count, depth, next_block, limit, &inode->index[i]) < 0)
            goto fail;
        remaining -= count;
    }
    return close(input);

fail:
    saved = errno;
    close(input);
    errno = saved;
    return -1;
}

static int write_inode(int fd, const super_block_t *sb, uint32_t ino, const inode_disk_t *inode)
{
    off_t offset = (off_t)sb->inode_firstblock * BLOCK_SIZE + (off_t)ino * sizeof(*inode);
    return write_at(fd, offset, inode, sizeof(*inode));
}

static int write_bitmap(int fd, uint32_t start, uint32_t used)
{
    uint8_t bytes[BLOCK_SIZE];
    while (used != 0) {
        uint32_t count = used < BIT_PER_BLOCK ? used : BIT_PER_BLOCK;
        size_t full = count / BIT_PER_BYTE;
        uint32_t tail = count % BIT_PER_BYTE;
        memset(bytes, 0xff, full);
        if (tail != 0)
            bytes[full] = (uint8_t)((1U << tail) - 1);
        if (write_block_payload(fd, start++, bytes, full + (tail != 0)) < 0)
            return -1;
        used -= count;
    }
    return 0;
}

static int write_seed_files(int fd, const super_block_t *sb, char **programs, size_t count)
{
    dentry_t entries[DENTRY_PER_BLOCK] = {{.name = "."}, {.name = ".."}};
    uint32_t root_block = sb->data_firstblock;
    uint32_t next_block = root_block + 1;
    for (size_t i = 0; i < count; i++) {
        const char *path = programs[i];
        const char *base = strrchr(path, '/');
        base = base != NULL ? base + 1 : path;
        size_t len = strlen(base);
        if (len >= 4 && strcmp(base + len - 4, ".elf") == 0)
            len -= 4;
        if (len == 0 || len >= MAXLEN_FILENAME) {
            fprintf(stderr, "invalid program name: %s\n", path);
            errno = EINVAL;
            return -1;
        }
        dentry_t *entry = &entries[i + 2];
        memcpy(entry->name, base, len);
        // Leave /dev available for kernel device initialization.
        if (strcmp(entry->name, "dev") == 0) {
            errno = EINVAL;
            return -1;
        }
        for (size_t j = 0; j < i + 2; j++) {
            if (strcmp(entries[j].name, entry->name) == 0) {
                fprintf(stderr, "duplicate program name: %s\n", entry->name);
                errno = EEXIST;
                return -1;
            }
        }
        uint32_t ino = (uint32_t)i + 1;
        entry->inode_num = little_endian32(ino);
        inode_disk_t inode;
        if (copy_executable(fd, path, &inode, &next_block, sb->total_blocks) < 0) {
            perror(path);
            return -1;
        }
        if (write_inode(fd, sb, ino, &inode) < 0)
            return -1;
    }
    uint32_t root_size = (uint32_t)(count + 2) * sizeof(dentry_t);
    inode_disk_t root = make_inode(INODE_TYPE_DIR, root_size);
    root.index[0] = little_endian32(root_block);
    if (write_inode(fd, sb, ROOT_INODE_NUM, &root) < 0 ||
        write_block_payload(fd, root_block, entries, root_size) < 0 ||
        write_bitmap(fd, sb->inode_bitmap_firstblock, (uint32_t)count + 1) < 0)
        return -1;
    return write_bitmap(fd, sb->data_bitmap_firstblock, next_block - root_block);
}

int main(int argc, char *argv[])
{
    if (argc < 2 || argv[1][0] == '\0' || (size_t)(argc - 2) > DENTRY_PER_BLOCK - 3) {
        fprintf(stderr, "usage: %s <new disk.img> [program.elf ...]\n", argv[0]);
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
        write_seed_files(fd, &sb, argv + 2, (size_t)(argc - 2)) < 0 || fsync(fd) < 0) {
        perror(temporary);
        close(fd);
    } else if (close(fd) < 0) {
        perror(temporary);
    } else if (link(temporary, path) < 0) {
        // Publish the complete image without replacing an existing file.
        perror(path);
    } else {
        printf("created %s (%" PRIu32 " blocks of %" PRIu32 " bytes) with %d Lab 9 programs\n",
               path, sb.total_blocks, sb.block_size, argc - 2);
        result = EXIT_SUCCESS;
    }
    unlink(temporary);
    free(temporary);
    return result;
}
