/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../lib/mod.h"

extern uint8 ram_disk_image_start[], ram_disk_image_end[];

static uint64 image_size(void)
{
    return (uint64)ram_disk_image_end - (uint64)ram_disk_image_start;
}

uint64 ram_disk_blocks(void)
{
    return image_size() / BLOCK_SIZE;
}

void ram_disk_init(void)
{
    assert(image_size() > 0 && image_size() % BLOCK_SIZE == 0,
           "ram_disk_init: invalid image size");
}

void ram_disk_rw(buffer_t *b, bool write)
{
    assert(b->block_num < ram_disk_blocks(), "ram_disk_rw: block outside image");
    // 缓存持有块对应的睡眠锁，同一块的读写不会并发。
    uint8 *block = ram_disk_image_start + (uint64)b->block_num * BLOCK_SIZE;
    if (write)
        memmove(block, b->data, BLOCK_SIZE);
    else
        memmove(b->data, block, BLOCK_SIZE);
}
