/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../lib/mod.h"
#include "../mem/mod.h"

static buffer_node_t buf_cache[N_BUFFER];
static buffer_node_t buf_head_active, buf_head_inactive;
static spinlock_t lk_buf_cache;

_Static_assert(BLOCK_SIZE == PGSIZE, "each buffer needs one physical page");

static void insert_node(buffer_node_t *node, buffer_node_t *head, bool at_front)
{
    if (node->next != NULL) {
        node->next->prev = node->prev;
        node->prev->next = node->next;
    }

    node->prev = at_front ? head : head->prev;
    node->next = at_front ? head->next : head;
    node->prev->next = node;
    node->next->prev = node;
}

static buffer_node_t *find_node(buffer_node_t *head, uint32 block_num)
{
    for (buffer_node_t *node = head->next; node != head; node = node->next)
        if (node->buf.block_num == block_num)
            return node;
    return NULL;
}

void buffer_init(void)
{
    spinlock_init(&lk_buf_cache, "buffer cache");
    buf_head_active.next = buf_head_active.prev = &buf_head_active;
    buf_head_inactive.next = buf_head_inactive.prev = &buf_head_inactive;
    for (uint32 i = 0; i < N_BUFFER; i++) {
        buffer_node_t *node = &buf_cache[i];
        node->buf.block_num = BLOCK_NUM_UNUSED;
        sleeplock_init(&node->buf.slk, "disk block");
        // 首次缺失时取不活跃尾部，因此编号较小的空条目先用。
        insert_node(node, &buf_head_inactive, true);
    }
}

static void buffer_disk_rw(buffer_t *buf, bool write)
{
    assert(sleeplock_holding(&buf->slk) && buf->data != NULL,
           "buffer_disk_rw: not locked or no data page");
#ifdef RAM_DISK
    ram_disk_rw(buf, write);
#else
    virtio_disk_rw(buf, write);
#endif
}

void buffer_write(buffer_t *buf)
{
    assert(buf->valid, "buffer_write: no cached contents");
    buffer_disk_rw(buf, true);
}

buffer_t *buffer_get(uint32 block_num)
{
    if (!fs_valid_block(block_num))
        return NULL;

    spinlock_acquire(&lk_buf_cache);
    buffer_node_t *node = find_node(&buf_head_active, block_num);
    if (node == NULL)
        node = find_node(&buf_head_inactive, block_num);

    bool hit = node != NULL;
    if (!hit) {
        node = buf_head_inactive.prev;
        if (node == &buf_head_inactive) {
            spinlock_release(&lk_buf_cache);
            return NULL;
        }
        if (node->buf.data == NULL) {
            node->buf.data = pmem_alloc(true);
            if (node->buf.data == NULL) {
                spinlock_release(&lk_buf_cache);
                return NULL;
            }
        }
        node->buf.block_num = block_num;
        node->buf.valid = false;
    }

    buffer_t *buf = &node->buf;
    buf->ref++;
    insert_node(node, &buf_head_active, hit);
    spinlock_release(&lk_buf_cache);

    // 等待锁时保留引用。第一个拿到锁的进程负责真正读盘。
    sleeplock_acquire(&buf->slk);
    if (!buf->valid) {
        buffer_disk_rw(buf, false);
        buf->valid = true;
    }
    return buf;
}

void buffer_put(buffer_t *buf)
{
    buffer_node_t *node = (buffer_node_t *)buf; // buf 是节点的首成员。
    sleeplock_release(&buf->slk);

    spinlock_acquire(&lk_buf_cache);
    assert(buf->ref > 0, "buffer_put: no reference");
    if (--buf->ref == 0)
        insert_node(node, &buf_head_inactive, true);
    spinlock_release(&lk_buf_cache);
}

uint32 buffer_freemem(uint32 buffer_count)
{
    uint32 freed = 0;
    spinlock_acquire(&lk_buf_cache);
    for (buffer_node_t *node = buf_head_inactive.prev;
         node != &buf_head_inactive && freed < buffer_count; node = node->prev) {
        buffer_t *buf = &node->buf;
        if (buf->data != NULL) {
            pmem_free((uint64)buf->data, true);
            buf->data = NULL;
            buf->valid = false;
            buf->block_num = BLOCK_NUM_UNUSED;
            freed++;
        }
    }
    spinlock_release(&lk_buf_cache);
    return freed;
}

typedef struct {
    int index;
    int ref;
    int block;
    uint64 page;
} buffer_snapshot_t;

static int snapshot_list(buffer_node_t *head, buffer_snapshot_t *items, bool *more)
{
    int count = 0;
    buffer_node_t *node = head->next;
    while (node != head && count < N_BUFFER_TEST) {
        items[count++] = (buffer_snapshot_t){
            .index = (int)(node - buf_cache), .ref = (int)node->buf.ref,
            .block = (int)node->buf.block_num, .page = (uint64)node->buf.data,
        };
        node = node->next;
    }
    *more = node != head;
    return count;
}

static void print_snapshot(const buffer_snapshot_t *items, int count, bool more)
{
    for (int i = 0; i < count; i++)
        printf("buffer %d(ref = %d): page(pa = %x) -> block[%d]\n",
               items[i].index, items[i].ref, items[i].page, items[i].block);
    if (more)
        printf("...\n");
    printf("over!\n");
}

void buffer_print_info(void)
{
    buffer_snapshot_t active[N_BUFFER_TEST], inactive[N_BUFFER_TEST];
    bool more_active, more_inactive;

    spinlock_acquire(&lk_buf_cache);
    int num_active = snapshot_list(&buf_head_active, active, &more_active);
    int num_inactive = snapshot_list(&buf_head_inactive, inactive, &more_inactive);
    spinlock_release(&lk_buf_cache);

    printf("buffer_cache information:\n1.active list:\n");
    print_snapshot(active, num_active, more_active);
    printf("2.inactive list:\n");
    print_snapshot(inactive, num_inactive, more_inactive);
}
