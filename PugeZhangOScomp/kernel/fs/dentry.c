/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../lib/mod.h"
#include "../mem/mod.h"
#include "../proc/mod.h"

_Static_assert(sizeof(dentry_t) == 64, "invalid directory entry size");
_Static_assert(BLOCK_SIZE % sizeof(dentry_t) == 0, "directory slots must fit in a block");

// Serialize namespace mutations. Directory and inode locks also protect readers.
static sleeplock_t namespace_lock;

void namespace_init(void)
{
    sleeplock_init(&namespace_lock, "namespace");
}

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

static bool special_name(const char *name)
{
    return name[0] == '.' &&
           (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'));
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

uint32 dentry_search_2(inode_t *ip, uint32 inode_num, char *name)
{
    if (name == NULL || !directory_locked(ip) || ip->disk_info.index[0] == 0 ||
        inode_num >= sb.total_inodes)
        return INVALID_INODE_NUM;
    buffer_t *buf = buffer_get(ip->disk_info.index[0]);
    if (buf == NULL)
        return INVALID_INODE_NUM;

    uint32 length = INVALID_INODE_NUM;
    const dentry_t *entries = (const dentry_t *)buf->data;
    for (uint32 i = 0; i < DENTRY_PER_BLOCK; i++) {
        if (entries[i].inode_num != inode_num)
            continue;
        int size = name_length(entries[i].name);
        if (size >= 0) {
            memmove(name, entries[i].name, (uint32)size + 1);
            length = (uint32)size;
            break;
        }
    }
    buffer_put(buf);
    return length;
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

static bool copy_entry_to_user(proc_t *p, uint64 dst, const dentry_t *entry)
{
    if (p == NULL || p->pgtbl == NULL || dst >= TRAPFRAME ||
        sizeof(*entry) > TRAPFRAME - dst)
        return false;

    // Each result slot is all or nothing even when it straddles user pages.
    const uint64 required = PTE_V | PTE_U | PTE_R | PTE_W;
    for (uint64 address = ALIGN_DOWN(dst, PGSIZE); address < dst + sizeof(*entry);
         address += PGSIZE) {
        pte_t *pte = vm_getpte(p->pgtbl, address, false);
        if (pte == NULL || (*pte & required) != required)
            return false;
    }
    return uvm_copyout(p->pgtbl, dst, (uint64)entry, sizeof(*entry)) == 0;
}

uint32 dentry_transmit(inode_t *ip, uint64 dst, uint32 len, bool is_user_dst)
{
    if (!directory_locked(ip))
        return INVALID_INODE_NUM;
    if (len < sizeof(dentry_t) || ip->disk_info.index[0] == 0)
        return 0;
    if (dst == 0 || dst > ~0ULL - len)
        return INVALID_INODE_NUM;
    buffer_t *buf = buffer_get(ip->disk_info.index[0]);
    if (buf == NULL)
        return INVALID_INODE_NUM;

    proc_t *p = is_user_dst ? myproc() : NULL;
    const dentry_t *entries = (const dentry_t *)buf->data;
    uint32 done = 0;
    for (uint32 i = 0; i < DENTRY_PER_BLOCK && len - done >= sizeof(dentry_t); i++) {
        if (name_length(entries[i].name) < 0 || entries[i].inode_num >= sb.total_inodes)
            continue;
        if (is_user_dst) {
            if (!copy_entry_to_user(p, dst + done, &entries[i])) {
                if (done == 0)
                    done = INVALID_INODE_NUM;
                break;
            }
        } else {
            memmove((void *)(dst + done), &entries[i], sizeof(dentry_t));
        }
        done += sizeof(dentry_t);
    }
    buffer_put(buf);
    return done;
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
    if (path == NULL || *path == '\0')
        return NULL;

    inode_t *current;
    if (*path == '/') {
        while (*path == '/')
            path++;
        if (*path == '\0')
            return find_parent ? NULL : inode_get(ROOT_INODE);
        current = inode_get(ROOT_INODE);
    } else {
        proc_t *p = myproc();
        current = p == NULL ? NULL : inode_dup(p->cwd);
    }
    while (current != NULL) {
        path = get_element(path, name);
        if (path == NULL)
            break;
        inode_lock(current);
        if (!directory_locked(current) || current->disk_info.nlink <= 0) {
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

uint32 inode_to_path(inode_t *ip, char *path, uint32 len)
{
    if (ip == NULL || path == NULL || len < 2)
        return INVALID_INODE_NUM;
    sleeplock_acquire(&namespace_lock);
    inode_t *current = inode_dup(ip);
    uint32 offset = len - 1;
    uint32 result = INVALID_INODE_NUM;
    path[offset] = '\0';
    while (current != NULL) {
        inode_lock(current);
        if (!directory_locked(current) || current->disk_info.nlink <= 0) {
            inode_unlock(current);
            break;
        }
        uint32 child_num = current->inode_num;
        if (child_num == ROOT_INODE) {
            if (offset == len - 1)
                path[--offset] = '/';
            inode_unlock(current);
            result = offset;
            break;
        }
        uint32 parent_num = dentry_search(current, "..");
        inode_unlock(current);
        if (parent_num == INVALID_INODE_NUM || parent_num == child_num)
            break;

        inode_put(current);
        current = inode_get(parent_num);
        if (current == NULL)
            break;
        char name[MAXLEN_FILENAME];
        inode_lock(current);
        uint32 size = dentry_search_2(current, child_num, name);
        inode_unlock(current);
        if (size >= offset || special_name(name))
            break;
        offset -= size;
        memmove(path + offset, name, size);
        path[--offset] = '/';
    }
    inode_put(current);
    sleeplock_release(&namespace_lock);
    return result;
}

inode_t *path_create_inode(char *path, uint16 type, uint16 major, uint16 minor)
{
    char name[MAXLEN_FILENAME];
    inode_t *created = NULL;
    sleeplock_acquire(&namespace_lock);
    inode_t *parent = path_to_parent_inode(path, name);
    if (parent != NULL && !special_name(name)) {
        inode_lock(parent);
        if (parent->disk_info.nlink > 0 && parent->disk_info.size < BLOCK_SIZE &&
            dentry_search(parent, name) == INVALID_INODE_NUM)
            created = inode_create(type, major, minor);
        if (created != NULL) {
            bool prepared = true;
            if (type == INODE_TYPE_DIR) {
                inode_lock(created);
                prepared = dentry_create(created, created->inode_num, ".") != INVALID_INODE_NUM &&
                           dentry_create(created, parent->inode_num, "..") != INVALID_INODE_NUM;
                inode_unlock(created);
            }
            if (!prepared || dentry_create(parent, created->inode_num, name) == INVALID_INODE_NUM) {
                inode_lock(created);
                created->disk_info.nlink = 0;
                inode_unlock(created);
                inode_put(created);
                created = NULL;
            }
        }
        inode_unlock(parent);
    }
    inode_put(parent);
    sleeplock_release(&namespace_lock);
    return created;
}

uint32 path_link(char *old_path, char *new_path)
{
    char name[MAXLEN_FILENAME];
    uint32 result = INVALID_INODE_NUM;
    sleeplock_acquire(&namespace_lock);
    inode_t *source = path_to_inode(old_path);
    inode_t *parent = source == NULL ? NULL : path_to_parent_inode(new_path, name);
    if (parent != NULL && parent != source && !special_name(name)) {
        inode_lock(parent);
        inode_lock(source);
        if (parent->disk_info.nlink > 0 && source->disk_info.type != INODE_TYPE_DIR &&
            source->disk_info.nlink > 0 && source->disk_info.nlink < 0x7fff &&
            dentry_create(parent, source->inode_num, name) != INVALID_INODE_NUM) {
            source->disk_info.nlink++;
            inode_rw(source, true);
            result = 0;
        }
        inode_unlock(source);
        inode_unlock(parent);
    }
    inode_put(parent);
    inode_put(source);
    sleeplock_release(&namespace_lock);
    return result;
}

// The structural entries in a directory do not count as removable children.
static bool directory_empty(inode_t *ip)
{
    if (!directory_locked(ip))
        return false;
    if (ip->disk_info.index[0] == 0)
        return true;
    buffer_t *buf = buffer_get(ip->disk_info.index[0]);
    if (buf == NULL)
        return false;
    bool empty = true;
    const dentry_t *entries = (const dentry_t *)buf->data;
    for (uint32 i = 0; i < DENTRY_PER_BLOCK; i++) {
        if (entries[i].name[0] != '\0' && !special_name(entries[i].name)) {
            empty = false;
            break;
        }
    }
    buffer_put(buf);
    return empty;
}

uint32 path_unlink(char *path)
{
    char name[MAXLEN_FILENAME];
    uint32 result = INVALID_INODE_NUM;
    inode_t *target = NULL;
    sleeplock_acquire(&namespace_lock);
    inode_t *parent = path_to_parent_inode(path, name);
    if (parent != NULL && !special_name(name)) {
        inode_lock(parent);
        uint32 number = dentry_search(parent, name);
        if (parent->disk_info.nlink > 0 && number != INVALID_INODE_NUM &&
            number != ROOT_INODE && number != parent->inode_num)
            target = inode_get(number);
        if (target != NULL) {
            inode_lock(target);
            if (target->disk_info.nlink > 0 &&
                (target->disk_info.type != INODE_TYPE_DIR || directory_empty(target)) &&
                dentry_delete(parent, name) == number) {
                target->disk_info.nlink--;
                inode_rw(target, true);
                result = 0;
            }
            inode_unlock(target);
        }
        inode_unlock(parent);
    }
    inode_put(target);
    inode_put(parent);
    sleeplock_release(&namespace_lock);
    return result;
}
