/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../lib/mod.h"
#include "../mem/mod.h"

#define INDEX_ENTRIES (BLOCK_SIZE / sizeof(uint32))

static inode_t inode_cache[N_INODE];
static bool deleting[N_INODE];
static spinlock_t lk_inode_cache;

_Static_assert(sizeof(inode_disk_t) == 64, "disk inode layout");
_Static_assert(INODE_BLOCK_INDEX_2 == INODE_INDEX_1 + 2 * INDEX_ENTRIES,
               "single indirect layout");
_Static_assert(INODE_BLOCK_INDEX_3 == INODE_BLOCK_INDEX_2 + INDEX_ENTRIES * INDEX_ENTRIES,
               "double indirect layout");

void inode_init(void)
{
    spinlock_init(&lk_inode_cache, "inode cache");
    for (int i = 0; i < N_INODE; ++i)
        sleeplock_init(&inode_cache[i].slk, "inode");
}

static bool is_data_block(uint32 block)
{
    return block >= sb.data_firstblock && block < sb.total_blocks;
}

static buffer_t *inode_block(const inode_t *ip)
{
    return buffer_get(sb.inode_firstblock + ip->inode_num / INODE_PER_BLOCK);
}

static inode_disk_t *inode_record(buffer_t *buf, const inode_t *ip)
{
    return (inode_disk_t *)buf->data + ip->inode_num % INODE_PER_BLOCK;
}

static void write_record(buffer_t *buf, const inode_t *ip)
{
    memmove(inode_record(buf, ip), &ip->disk_info, sizeof(ip->disk_info));
    buffer_write(buf);
}

void inode_rw(inode_t *ip, bool write)
{
    assert(ip != NULL && sleeplock_holding(&ip->slk) &&
           ip->inode_num < sb.total_inodes, "inode_rw: invalid inode");
    buffer_t *buf = inode_block(ip);
    assert(buf != NULL, "inode_rw: no buffer");
    if (write)
        write_record(buf, ip);
    else {
        memmove(&ip->disk_info, inode_record(buf, ip), sizeof(ip->disk_info));
        ip->valid_info = true;
    }
    buffer_put(buf);
}

inode_t *inode_get(uint32 inode_num)
{
    if (inode_num >= sb.total_inodes)
        return NULL;

    spinlock_acquire(&lk_inode_cache);
    inode_t *idle = NULL;
    for (int i = 0; i < N_INODE; ++i) {
        inode_t *ip = &inode_cache[i];
        if (ip->ref == 0) {
            if (idle == NULL)
                idle = ip;
        } else if (ip->inode_num == inode_num) {
            if (deleting[i] || ip->ref == (uint32)-1) {
                spinlock_release(&lk_inode_cache);
                return NULL;
            }
            ip->ref++;
            spinlock_release(&lk_inode_cache);
            return ip;
        }
    }

    if (idle != NULL) {
        idle->inode_num = inode_num;
        idle->valid_info = false;
        idle->ref = 1;
    }
    spinlock_release(&lk_inode_cache);
    return idle;
}

inode_t *inode_create(uint16 type, uint16 major, uint16 minor)
{
    if (type > INODE_TYPE_DIVICE)
        return NULL;
    uint32 number = bitmap_alloc_inode();
    if (number == INVALID_INODE_NUM || number == ROOT_INODE)
        return NULL;

    inode_t *ip = inode_get(number);
    if (ip == NULL)
        goto release_number;

    sleeplock_acquire(&ip->slk);
    buffer_t *buf = inode_block(ip);
    if (buf == NULL) {
        sleeplock_release(&ip->slk);
        inode_put(ip);
        goto release_number;
    }
    memset(&ip->disk_info, 0, sizeof(ip->disk_info));
    ip->disk_info.type = type;
    ip->disk_info.major = major;
    ip->disk_info.minor = minor;
    ip->disk_info.nlink = 1;
    ip->valid_info = true;
    write_record(buf, ip);
    buffer_put(buf);
    sleeplock_release(&ip->slk);
    return ip;

release_number:
    assert(bitmap_free_inode(number), "inode_create: could not restore inode bit");
    return NULL;
}

inode_t *inode_dup(inode_t *ip)
{
    if (ip == NULL)
        return NULL;
    spinlock_acquire(&lk_inode_cache);
    assert(ip->ref > 0 && !deleting[ip - inode_cache] && ip->ref != (uint32)-1,
           "inode_dup: invalid reference");
    ip->ref++;
    spinlock_release(&lk_inode_cache);
    return ip;
}

void inode_lock(inode_t *ip)
{
    assert(ip != NULL, "inode_lock: missing inode");
    sleeplock_acquire(&ip->slk);
    if (!ip->valid_info)
        inode_rw(ip, false);
}

void inode_unlock(inode_t *ip)
{
    sleeplock_release(&ip->slk);
}

static void free_branch(uint32 block, uint32 depth)
{
    if (block == 0)
        return;
    assert(is_data_block(block), "inode_delete: invalid data block");
    if (depth != 0) {
        buffer_t *buf = buffer_get(block);
        assert(buf != NULL, "inode_delete: invalid index buffer");
        const uint32 *entries = (const uint32 *)buf->data;
        for (uint32 i = 0; i < INDEX_ENTRIES; ++i)
            free_branch(entries[i], depth - 1);
        buffer_put(buf);
    }
    assert(bitmap_free_block(block), "inode_delete: could not release block");
}

static void free_data_blocks(const uint32 *index)
{
    for (int i = 0; i < INODE_INDEX_1; ++i)
        free_branch(index[i], 0);
    for (int i = INODE_INDEX_1; i < INODE_INDEX_2; ++i)
        free_branch(index[i], 1);
    for (int i = INODE_INDEX_2; i < INODE_INDEX_3; ++i)
        free_branch(index[i], 2);
}

void inode_delete(inode_t *ip)
{
    assert(ip != NULL && sleeplock_holding(&ip->slk) && ip->valid_info &&
           ip->disk_info.nlink == 0 && ip->inode_num != ROOT_INODE &&
           ip->inode_num < sb.total_inodes, "inode_delete: invalid inode");

    spinlock_acquire(&lk_inode_cache);
    assert(ip->ref == 1, "inode_delete: other references");
    deleting[ip - inode_cache] = true;
    spinlock_release(&lk_inode_cache);

    uint32 number = ip->inode_num;
    uint32 blocks[INODE_INDEX_3];
    memmove(blocks, ip->disk_info.index, sizeof(blocks));
    memset(&ip->disk_info, 0, sizeof(ip->disk_info));
    inode_rw(ip, true);
    free_data_blocks(blocks);

    // Detach the old cache entry before making the on-disk number reusable.
    spinlock_acquire(&lk_inode_cache);
    ip->inode_num = INVALID_INODE_NUM;
    ip->valid_info = false;
    spinlock_release(&lk_inode_cache);
    assert(bitmap_free_inode(number), "inode_delete: could not release inode bit");
}

void inode_put(inode_t *ip)
{
    if (ip == NULL)
        return;

    sleeplock_acquire(&ip->slk);
    spinlock_acquire(&lk_inode_cache);
    assert(ip->ref > 0, "inode_put: missing reference");
    if (ip->ref == 1 && ip->valid_info && ip->disk_info.nlink == 0 &&
        ip->inode_num != ROOT_INODE) {
        deleting[ip - inode_cache] = true;
        spinlock_release(&lk_inode_cache);
        inode_delete(ip);
        spinlock_acquire(&lk_inode_cache);
    }
    if (--ip->ref == 0)
        deleting[ip - inode_cache] = false;
    spinlock_release(&lk_inode_cache);
    sleeplock_release(&ip->slk);
}

// Return the locked data buffer. Publish an index only after its child exists.
static buffer_t *map_branch(uint32 *slot, uint32 logical, uint32 depth, bool add)
{
    uint32 block = *slot;
    bool allocated = block == 0;
    if (allocated) {
        if (!add)
            return NULL;
        block = bitmap_alloc_block();
        if (block == BLOCK_NUM_UNUSED)
            return NULL;
    } else if (!is_data_block(block)) {
        return NULL;
    }

    buffer_t *buf = buffer_get(block);
    if (buf == NULL)
        goto rollback;
    if (allocated)
        memset(buf->data, 0, BLOCK_SIZE);

    if (depth == 0) {
        *slot = block;
        return buf;
    }

    uint32 stride = depth == 1 ? 1 : INDEX_ENTRIES;
    uint32 *child = (uint32 *)buf->data + logical / stride;
    uint32 old = *child;
    buffer_t *data = map_branch(child, logical % stride, depth - 1, add);
    if (data != NULL) {
        if (*child != old)
            buffer_write(buf);
        *slot = block;
    }
    buffer_put(buf);
    if (data != NULL)
        return data;

rollback:
    if (allocated)
        assert(bitmap_free_block(block), "inode write: could not restore block bit");
    return NULL;
}

static buffer_t *locate_or_add_block(inode_t *ip, uint32 block, bool add)
{
    uint32 *index = ip->disk_info.index;
    if (block < INODE_BLOCK_INDEX_1)
        return map_branch(&index[block], 0, 0, add);
    if (block < INODE_BLOCK_INDEX_2) {
        block -= INODE_BLOCK_INDEX_1;
        return map_branch(&index[INODE_INDEX_1 + block / INDEX_ENTRIES],
                          block % INDEX_ENTRIES, 1, add);
    }
    if (block < INODE_BLOCK_INDEX_3)
        return map_branch(&index[INODE_INDEX_2], block - INODE_BLOCK_INDEX_2, 2, add);
    return NULL;
}

// A chunk stays inside one disk block and, for user buffers, one user page.
static uint32 transfer_count(uint32 offset, uint32 remaining, uint64 address, bool user)
{
    uint32 count = BLOCK_SIZE - offset % BLOCK_SIZE;
    count = MIN(count, remaining);
    if (user)
        count = MIN(count, PGSIZE - address % PGSIZE);
    return count;
}

static bool user_page_access(pgtbl_t pgtbl, uint64 address, uint64 perm)
{
    if (pgtbl == NULL || address >= TRAPFRAME)
        return false;
    pte_t *pte = vm_getpte(pgtbl, address, false);
    uint64 required = PTE_V | PTE_U | perm;
    return pte != NULL && (*pte & required) == required && !PTE_CHECK(*pte);
}

uint32 inode_read_data(inode_t *ip, uint32 offset, uint32 len, void *dst, bool is_user_dst)
{
    assert(ip != NULL && sleeplock_holding(&ip->slk), "inode_read_data: lock required");
    if (ip->disk_info.type != INODE_TYPE_DATA || offset >= ip->disk_info.size || dst == NULL)
        return 0;

    proc_t *p = is_user_dst ? myproc() : NULL;
    pgtbl_t pgtbl = p == NULL ? NULL : p->pgtbl;
    if (is_user_dst && ((uint64)dst >= TRAPFRAME || pgtbl == NULL))
        return 0;

    uint32 total = MIN(len, ip->disk_info.size - offset);
    uint32 done = 0;
    while (done < total) {
        uint32 position = offset + done;
        uint64 address = (uint64)dst + done;
        uint32 count = transfer_count(position, total - done, address, is_user_dst);
        buffer_t *buf = locate_or_add_block(ip, position / BLOCK_SIZE, false);
        if (buf == NULL)
            break;
        const void *data = buf->data + position % BLOCK_SIZE;
        int result = 0;
        if (is_user_dst)
            result = uvm_copyout(pgtbl, address, (uint64)data, count);
        else
            memmove((void *)address, data, count);
        buffer_put(buf);
        if (result < 0)
            break;
        done += count;
    }
    return done;
}

uint32 inode_write_data(inode_t *ip, uint32 offset, uint32 len, void *src, bool is_user_src)
{
    assert(ip != NULL && sleeplock_holding(&ip->slk), "inode_write_data: lock required");
    if (ip->disk_info.type != INODE_TYPE_DATA || offset > ip->disk_info.size || src == NULL)
        return 0;

    proc_t *p = is_user_src ? myproc() : NULL;
    pgtbl_t pgtbl = p == NULL ? NULL : p->pgtbl;
    if (is_user_src && ((uint64)src >= TRAPFRAME || pgtbl == NULL))
        return 0;

    uint32 total = MIN(len, INODE_MAX_SIZE - offset);
    uint32 old_size = ip->disk_info.size;
    buffer_t *metadata = NULL;
    if (offset + total > old_size) {
        // Reserve the publication buffer before any operation can grow the file.
        metadata = inode_block(ip);
        if (metadata == NULL)
            return 0;
    }

    uint32 done = 0;
    while (done < total) {
        uint32 position = offset + done;
        uint64 address = (uint64)src + done;
        uint32 count = transfer_count(position, total - done, address, is_user_src);
        if (is_user_src && !user_page_access(pgtbl, address, PTE_R))
            break;
        buffer_t *buf = locate_or_add_block(ip, position / BLOCK_SIZE,
                                           position >= ip->disk_info.size);
        if (buf == NULL)
            break;
        void *data = buf->data + position % BLOCK_SIZE;
        if (is_user_src) {
            // This user page was checked before changing the block map.
            int result = uvm_copyin(pgtbl, (uint64)data, address, count);
            assert(result == 0, "inode_write_data: user page changed");
        } else {
            memmove(data, (const void *)address, count);
        }
        buffer_write(buf);
        buffer_put(buf);
        done += count;
        if (offset + done > ip->disk_info.size)
            ip->disk_info.size = offset + done;
    }
    if (metadata != NULL) {
        if (ip->disk_info.size != old_size)
            write_record(metadata, ip);
        buffer_put(metadata);
    }
    return done;
}

void inode_print(inode_t *ip, char *name)
{
    static const char *const types[] = {"DATA", "DIR", "DEVICE"};
    assert(ip != NULL && sleeplock_holding(&ip->slk), "inode_print: lock required");

    spinlock_acquire(&lk_inode_cache);
    uint32 refs = ip->ref;
    spinlock_release(&lk_inode_cache);

    uint32 type = ip->disk_info.type;
    printf("inode %s:\n", name);
    printf("ref = %d, inode_num = %d, valid_info = %d\n",
           (int)refs, (int)ip->inode_num, (int)ip->valid_info);
    printf("type = %s, major = %d, minor = %d, nlink = %d, size = %d\n",
           type < sizeof(types) / sizeof(*types) ? types[type] : "UNKNOWN",
           ip->disk_info.major, ip->disk_info.minor, ip->disk_info.nlink,
           (int)ip->disk_info.size);
    printf("index_list = [ ");
    for (int i = 0; i < INODE_INDEX_1; ++i)
        printf("%d ", (int)ip->disk_info.index[i]);
    printf("] [ ");
    for (int i = INODE_INDEX_1; i < INODE_INDEX_2; ++i)
        printf("%d ", (int)ip->disk_info.index[i]);
    printf("] [ ");
    for (int i = INODE_INDEX_2; i < INODE_INDEX_3; ++i)
        printf("%d ", (int)ip->disk_info.index[i]);
    printf("]\n\n");
}
