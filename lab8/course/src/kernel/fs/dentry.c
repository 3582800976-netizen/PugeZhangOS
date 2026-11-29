#include "mod.h"
#include "../lib/mod.h"

_Static_assert(sizeof(dentry_t) == 64, "invalid directory entry size");
_Static_assert(BLOCK_SIZE % sizeof(dentry_t) == 0, "directory slots must fit in a block");

// 目录只用一个数据块。size 统计仍在使用的槽位，查找时需要扫描整块。
static bool directory_locked(inode_t *ip)
{
    if (ip == NULL || !sleeplock_holding(&ip->slk) ||
        ip->disk_info.type != INODE_TYPE_DIR || ip->disk_info.size > BLOCK_SIZE ||
        ip->disk_info.size % sizeof(dentry_t) != 0)
        return false;

    uint32 block = ip->disk_info.index[0];
    if (block == 0)
        return ip->disk_info.size == 0;
    return block >= sb.data_firstblock && block < sb.total_blocks;
}

static int name_length(const char *name)
{
    if (name == NULL || *name == '\0')
        return -1;
    for (int length = 0; length < MAXLEN_FILENAME; length++) {
        if (name[length] == '/')
            return -1;
        if (name[length] == '\0')
            return length;
    }
    return -1;
}

static bool name_matches(const dentry_t *entry, const char *name, int length)
{
    for (int i = 0; i < length; i++)
        if (entry->name[i] != name[i])
            return false;
    return entry->name[length] == '\0';
}

uint32 dentry_search(inode_t *ip, char *name)
{
    int length = name_length(name);
    if (length < 0 || !directory_locked(ip) || ip->disk_info.index[0] == 0)
        return INVALID_INODE_NUM;
    buffer_t *buf = buffer_get(ip->disk_info.index[0]);
    if (buf == NULL)
        return INVALID_INODE_NUM;

    uint32 inode_num = INVALID_INODE_NUM;
    const dentry_t *entries = (const dentry_t *)buf->data;
    for (uint32 i = 0; i < DENTRY_PER_BLOCK; i++) {
        if (name_matches(&entries[i], name, length)) {
            if (entries[i].inode_num < sb.total_inodes)
                inode_num = entries[i].inode_num;
            break;
        }
    }
    buffer_put(buf);
    return inode_num;
}

uint32 dentry_create(inode_t *ip, uint32 inode_num, char *name)
{
    int length = name_length(name);
    if (length < 0 || inode_num >= sb.total_inodes || !directory_locked(ip) ||
        ip->disk_info.size == BLOCK_SIZE)
        return INVALID_INODE_NUM;

    uint32 block = ip->disk_info.index[0];
    bool new_block = block == 0;
    if (new_block) {
        block = bitmap_alloc_block();
        if (block == BLOCK_NUM_UNUSED)
            return INVALID_INODE_NUM;
    }
    buffer_t *buf = buffer_get(block);
    if (buf == NULL) {
        if (new_block)
            bitmap_free_block(block);
        return INVALID_INODE_NUM;
    }

    dentry_t *entries = (dentry_t *)buf->data;
    uint32 slot = DENTRY_PER_BLOCK;
    if (new_block) {
        memset(buf->data, 0, BLOCK_SIZE);
        slot = 0;
    } else {
        for (uint32 i = 0; i < DENTRY_PER_BLOCK; i++) {
            if (name_matches(&entries[i], name, length)) {
                buffer_put(buf);
                return INVALID_INODE_NUM;
            }
            if (slot == DENTRY_PER_BLOCK && entries[i].name[0] == '\0')
                slot = i;
        }
    }
    if (slot == DENTRY_PER_BLOCK) {
        buffer_put(buf);
        return INVALID_INODE_NUM;
    }

    memset(&entries[slot], 0, sizeof(entries[slot]));
    memmove(entries[slot].name, name, (uint32)length);
    entries[slot].inode_num = inode_num;
    buffer_write(buf);
    buffer_put(buf);
    ip->disk_info.index[0] = block;
    ip->disk_info.size += sizeof(dentry_t);
    // 目录项和目录 inode 的 size/index 都需要写回磁盘。链接计数由调用方管理。
    inode_rw(ip, true);
    return slot * sizeof(dentry_t);
}

uint32 dentry_delete(inode_t *ip, char *name)
{
    int length = name_length(name);
    if (length < 0 || !directory_locked(ip) || ip->disk_info.size < sizeof(dentry_t))
        return INVALID_INODE_NUM;
    buffer_t *buf = buffer_get(ip->disk_info.index[0]);
    if (buf == NULL)
        return INVALID_INODE_NUM;

    dentry_t *entries = (dentry_t *)buf->data;
    uint32 inode_num = INVALID_INODE_NUM;
    for (uint32 i = 0; i < DENTRY_PER_BLOCK; i++) {
        if (name_matches(&entries[i], name, length) && entries[i].inode_num < sb.total_inodes) {
            inode_num = entries[i].inode_num;
            memset(&entries[i], 0, sizeof(entries[i]));
            buffer_write(buf);
            break;
        }
    }
    buffer_put(buf);
    if (inode_num != INVALID_INODE_NUM) {
        ip->disk_info.size -= sizeof(dentry_t);
        inode_rw(ip, true);
    }
    return inode_num;
}

void dentry_print(inode_t *ip)
{
    assert(directory_locked(ip), "dentry_print: invalid directory");
    printf("inode_num = %d, dentries:\n", (int)ip->inode_num);
    if (ip->disk_info.index[0] == 0) {
        printf("\n");
        return;
    }

    buffer_t *buf = buffer_get(ip->disk_info.index[0]);
    if (buf == NULL) {
        printf("directory block unavailable\n\n");
        return;
    }
    const dentry_t *entries = (const dentry_t *)buf->data;
    for (uint32 i = 0; i < DENTRY_PER_BLOCK; i++) {
        if (entries[i].name[0] != '\0') {
            char name[MAXLEN_FILENAME + 1];
            memmove(name, entries[i].name, MAXLEN_FILENAME);
            name[MAXLEN_FILENAME] = '\0';
            printf("dentry: offset = %d, inode_num = %d, name = %s\n",
                   (int)(i * sizeof(dentry_t)), (int)entries[i].inode_num, name);
        }
    }
    buffer_put(buf);
    printf("\n");
}

// 输入从一个非空的路径分量开始，返回下一个分量或字符串末尾。
static const char *get_element(const char *path, char *name)
{
    int length = 0;
    while (path[length] != '\0' && path[length] != '/') {
        if (length == MAXLEN_FILENAME - 1)
            return NULL;
        length++;
    }
    memmove(name, path, (uint32)length);
    name[length] = '\0';
    path += length;
    while (*path == '/')
        path++;
    return path;
}

static inode_t *__path_to_inode(const char *path, char *name, bool find_parent)
{
    if (name == NULL)
        return NULL;
    name[0] = '\0';
    if (path == NULL || *path != '/')
        return NULL;
    while (*path == '/')
        path++;
    if (*path == '\0')
        return find_parent ? NULL : inode_get(ROOT_INODE);

    inode_t *current = inode_get(ROOT_INODE);
    while (current != NULL) {
        path = get_element(path, name);
        if (path == NULL)
            break;
        inode_lock(current);
        if (current->disk_info.type != INODE_TYPE_DIR) {
            inode_unlock(current);
            break;
        }
        if (find_parent && *path == '\0') {
            inode_unlock(current);
            return current;
        }

        uint32 inode_num = dentry_search(current, name);
        // 获取下一级引用后再放开当前目录，避免查找后槽位被删。
        inode_t *next = inode_num == INVALID_INODE_NUM ? NULL : inode_get(inode_num);
        inode_unlock(current);
        inode_put(current);
        if (*path == '\0' && next != NULL)
            return next;
        current = next;
    }
    if (current != NULL)
        inode_put(current);
    name[0] = '\0';
    return NULL;
}

inode_t *path_to_inode(char *path)
{
    char name[MAXLEN_FILENAME];
    return __path_to_inode(path, name, false);
}

inode_t *path_to_parent_inode(char *path, char *name)
{
    return __path_to_inode(path, name, true);
}
