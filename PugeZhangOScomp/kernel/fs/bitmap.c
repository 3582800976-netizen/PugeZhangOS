/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../lib/mod.h"

#define NO_BITMAP_ENTRY ((uint32)-1)

typedef struct {
    uint32 bitmap_start;
    uint32 count;
    uint32 number_base;
} bitmap_region_t;

static bitmap_region_t bitmap_region(bool data)
{
    if (data)
        return (bitmap_region_t){sb.data_bitmap_firstblock, sb.data_blocks, sb.data_firstblock};
    return (bitmap_region_t){sb.inode_bitmap_firstblock, sb.total_inodes, 0};
}

static uint8 bit_mask(uint32 index)
{
    return (uint8)(1U << (index % BIT_PER_BYTE));
}

static uint32 bitmap_search_and_set(buffer_t *buf, uint32 valid_count)
{
    for (uint32 first = 0; first < valid_count; first += BIT_PER_BYTE) {
        uint8 *byte = &buf->data[first / BIT_PER_BYTE];
        if (*byte == 0xff)
            continue;
        for (uint32 bit = 0; bit < BIT_PER_BYTE && first + bit < valid_count; bit++) {
            uint8 mask = (uint8)(1U << bit);
            if (!(*byte & mask)) {
                *byte |= mask;
                return first + bit;
            }
        }
    }
    return NO_BITMAP_ENTRY;
}

static uint32 bitmap_alloc(bitmap_region_t region)
{
    for (uint32 offset = 0; offset < region.count;) {
        uint32 count = region.count - offset;
        if (count > BIT_PER_BLOCK)
            count = BIT_PER_BLOCK;

        buffer_t *buf = buffer_get(region.bitmap_start + offset / BIT_PER_BLOCK);
        if (buf == NULL)
            return NO_BITMAP_ENTRY;
        uint32 index = bitmap_search_and_set(buf, count);
        if (index != NO_BITMAP_ENTRY)
            buffer_write(buf);
        buffer_put(buf);
        if (index != NO_BITMAP_ENTRY)
            return region.number_base + offset + index;
        offset += count;
    }
    return NO_BITMAP_ENTRY;
}

uint32 bitmap_alloc_block(void)
{
    return bitmap_alloc(bitmap_region(true));
}

uint32 bitmap_alloc_inode(void)
{
    return bitmap_alloc(bitmap_region(false));
}

static bool bitmap_clear(uint32 bitmap_block_num, uint32 index)
{
    buffer_t *buf = buffer_get(bitmap_block_num);
    if (buf == NULL)
        return false;
    uint8 *byte = &buf->data[index / BIT_PER_BYTE];
    uint8 mask = bit_mask(index);
    bool was_allocated = (*byte & mask) != 0;
    if (was_allocated) {
        *byte &= (uint8)~mask;
        buffer_write(buf);
    }
    buffer_put(buf);
    return was_allocated;
}

static bool bitmap_free(bitmap_region_t region, uint32 number)
{
    if (number < region.number_base)
        return false;
    uint32 offset = number - region.number_base;
    if (offset >= region.count)
        return false;
    return bitmap_clear(region.bitmap_start + offset / BIT_PER_BLOCK,
                        offset % BIT_PER_BLOCK);
}

bool bitmap_free_block(uint32 block_num)
{
    return bitmap_free(bitmap_region(true), block_num);
}

bool bitmap_free_inode(uint32 inode_num)
{
    return bitmap_free(bitmap_region(false), inode_num);
}

bool bitmap_print(bool print_data_bitmap)
{
    bitmap_region_t region = bitmap_region(print_data_bitmap);
    printf("%s bitmap alloced bits:\n", print_data_bitmap ? "data" : "inode");
    for (uint32 offset = 0; offset < region.count;) {
        uint32 count = region.count - offset;
        if (count > BIT_PER_BLOCK)
            count = BIT_PER_BLOCK;

        buffer_t *buf = buffer_get(region.bitmap_start + offset / BIT_PER_BLOCK);
        if (buf == NULL) {
            printf("bitmap unavailable\n");
            return false;
        }
        for (uint32 index = 0; index < count; index++)
            if (buf->data[index / BIT_PER_BYTE] & bit_mask(index))
                printf("%d ", (int)(region.number_base + offset + index));
        buffer_put(buf);
        offset += count;
    }
    printf("over!\n\n");
    return true;
}
