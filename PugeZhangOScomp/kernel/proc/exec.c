/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../fs/mod.h"

#define ELF_CLASS64 2
#define ELF_LITTLE_ENDIAN 1
#define ELF_CURRENT 1
#define ELF_TYPE_EXEC 2
#define ELF_MACHINE_RISCV 243
#define ELF_PROG_DYNAMIC 2
#define ELF_PROG_INTERP 3
#define ELF_MAX_PROGRAM_HEADERS 64

_Static_assert(sizeof(elf_header_t) == 64, "ELF64 header size");
_Static_assert(sizeof(program_header_t) == 56, "ELF64 program header size");

static bool read_elf_header(inode_t *ip, elf_header_t *eh)
{
    uint64 size = ip->disk_info.size;
    if (ip->disk_info.type != INODE_TYPE_DATA ||
        inode_read_data(ip, 0, sizeof(*eh), eh, false) != sizeof(*eh))
        return false;
    return eh->magic == ELF_MAGIC && eh->elf[0] == ELF_CLASS64 &&
           eh->elf[1] == ELF_LITTLE_ENDIAN && eh->elf[2] == ELF_CURRENT &&
           eh->type == ELF_TYPE_EXEC && eh->machine == ELF_MACHINE_RISCV &&
           eh->version == ELF_CURRENT && eh->eh_size == sizeof(*eh) &&
           eh->ph_ent_size == sizeof(program_header_t) && eh->ph_ent_num != 0 &&
           eh->ph_ent_num <= ELF_MAX_PROGRAM_HEADERS &&
           eh->ph_off >= sizeof(*eh) && eh->ph_off <= size &&
           eh->ph_ent_num <= (size - eh->ph_off) / sizeof(program_header_t) &&
           (eh->entry & 1) == 0;
}

static int segment_permissions(uint32 flags)
{
    const uint32 mask = ELF_PROG_FLAG_READ | ELF_PROG_FLAG_WRITE | ELF_PROG_FLAG_EXEC;
    if ((flags & ~mask) != 0 || (flags & (ELF_PROG_FLAG_READ | ELF_PROG_FLAG_EXEC)) == 0)
        return -1;
    if ((flags & ELF_PROG_FLAG_WRITE) &&
        (!(flags & ELF_PROG_FLAG_READ) || (flags & ELF_PROG_FLAG_EXEC)))
        return -1;

    int perm = PTE_U;
    if (flags & ELF_PROG_FLAG_READ)
        perm |= PTE_R;
    if (flags & ELF_PROG_FLAG_WRITE)
        perm |= PTE_W;
    if (flags & ELF_PROG_FLAG_EXEC)
        perm |= PTE_X;
    return perm;
}

static void *map_user_page(pgtbl_t pgtbl, uint64 va, int permissions)
{
    void *page = pmem_alloc(false);
    if (page == NULL)
        return NULL;
    if (vm_mappages(pgtbl, va, (uint64)page, PGSIZE, permissions) < 0) {
        pmem_free((uint64)page, false);
        return NULL;
    }
    return page;
}

static bool load_segment(inode_t *ip, pgtbl_t pgtbl, const program_header_t *ph,
                         uint64 begin, uint64 end, int perm)
{
    uint64 file_end = ph->va + ph->file_size;
    for (uint64 va = begin; va < end; va += PGSIZE) {
        // The allocator clears new pages, including the BSS and the padding at the end.
        uint8 *page = map_user_page(pgtbl, va, perm);
        if (page == NULL)
            return false;
        uint64 first = va > ph->va ? va : ph->va;
        if (first < file_end) {
            uint64 last = MIN(va + PGSIZE, file_end);
            uint32 count = (uint32)(last - first);
            uint32 offset = (uint32)(ph->off + first - ph->va);
            // Copy via the kernel mapping, so user pages have their final permissions throughout.
            if (inode_read_data(ip, offset, count, page + (first - va), false) != count)
                return false;
        }
    }
    return true;
}

static bool prepare_heap(pgtbl_t pgtbl, inode_t *ip, const elf_header_t *eh,
                         uint64 *heap_start)
{
    uint64 file_size = ip->disk_info.size;
    uint64 high = USER_BASE;
    bool executable_entry = false;

    for (uint32 i = 0; i < eh->ph_ent_num; i++) {
        program_header_t ph;
        uint32 offset = (uint32)(eh->ph_off + (uint64)i * sizeof(ph));
        if (inode_read_data(ip, offset, sizeof(ph), &ph, false) != sizeof(ph))
            return false;
        if (ph.type == ELF_PROG_DYNAMIC || ph.type == ELF_PROG_INTERP)
            return false;
        if (ph.type != ELF_PROG_LOAD)
            continue;
        if (ph.file_size > ph.mem_size || ph.off > file_size ||
            ph.file_size > file_size - ph.off)
            return false;
        if (ph.mem_size == 0)
            continue;
        if (ph.va < USER_BASE || ph.va >= MMAP_BEGIN ||
            ph.mem_size > MMAP_BEGIN - ph.va)
            return false;
        if ((ph.va & (PGSIZE - 1)) != (ph.off & (PGSIZE - 1)))
            return false;
        if (ph.align > 1 && ((ph.align & (ph.align - 1)) != 0 ||
                            (ph.va & (ph.align - 1)) != (ph.off & (ph.align - 1))))
            return false;

        uint64 begin = ALIGN_DOWN(ph.va, PGSIZE);
        uint64 end = ALIGN_UP(ph.va + ph.mem_size, PGSIZE);
        int perm = segment_permissions(ph.flags);
        // The course linker emits load segments in VA order, with distinct pages.
        if (begin < high || perm < 0 || !load_segment(ip, pgtbl, &ph, begin, end, perm))
            return false;
        high = end;
        if ((perm & PTE_X) && eh->entry >= ph.va && eh->entry - ph.va < ph.file_size)
            executable_entry = true;
    }
    if (!executable_entry)
        return false;
    *heap_start = high;
    return true;
}

static int prepare_stack(pgtbl_t pgtbl, char **argv, trapframe_t *tf)
{
    const uint64 base = TRAPFRAME - PGSIZE;
    uint64 sp = TRAPFRAME;
    uint64 user_argv[ELF_MAXARGS + 1];
    uint32 argc = 0;

    if (map_user_page(pgtbl, base, PTE_U | PTE_R | PTE_W) == NULL)
        return -1;

    for (; argv != NULL && argv[argc] != NULL; argc++) {
        if (argc == ELF_MAXARGS)
            return -1;
        const char *arg = argv[argc];
        uint32 len = 0;
        while (len < ELF_MAXARG_LEN && arg[len] != '\0')
            len++;
        if (len == ELF_MAXARG_LEN)
            return -1;
        len++;
        sp = ALIGN_DOWN(sp - len, 16);
        if (sp < base || uvm_copyout(pgtbl, sp, (uint64)arg, len) < 0)
            return -1;
        user_argv[argc] = sp;
    }
    user_argv[argc] = 0;
    uint32 vector_bytes = (argc + 1) * sizeof(uint64);
    sp = ALIGN_DOWN(sp - vector_bytes, 16);
    if (sp < base || uvm_copyout(pgtbl, sp, (uint64)user_argv, vector_bytes) < 0)
        return -1;

    tf->sp = sp;
    tf->a0 = argc;
    tf->a1 = sp;
    return (int)argc;
}

static void set_exec_name(proc_t *p, const char *path)
{
    const char *name = path;
    for (const char *s = path; *s != '\0'; s++) {
        if (*s == '/')
            name = s + 1;
    }
    uint32 count = 0;
    while (count + 1 < sizeof(p->name) && name[count] != '\0') {
        p->name[count] = name[count];
        count++;
    }
    p->name[count] = '\0';
}

int proc_exec(char *path, char **argv)
{
    proc_t *p = myproc();
    if (p == NULL || path == NULL)
        return -1;
    inode_t *ip = path_to_inode(path);
    if (ip == NULL)
        return -1;

    trapframe_t *new_tf = NULL;
    pgtbl_t new_pgtbl = NULL;
    elf_header_t eh;
    uint64 heap_start;
    inode_lock(ip);
    if (!read_elf_header(ip, &eh))
        goto file_error;
    new_tf = pmem_alloc(true);
    if (new_tf == NULL)
        goto file_error;
    new_pgtbl = proc_pgtbl_init((uint64)new_tf);
    if (new_pgtbl == NULL || !prepare_heap(new_pgtbl, ip, &eh, &heap_start))
        goto file_error;
    inode_unlock(ip);
    inode_put(ip);

    int argc = prepare_stack(new_pgtbl, argv, new_tf);
    if (argc < 0)
        goto bad_image;
    new_tf->user_to_kern_epc = eh.entry;

    // Keep the old user image until segment loading and argument setup have both succeeded.
    pgtbl_t old_pgtbl = p->pgtbl;
    trapframe_t *old_tf = p->tf;
    mmap_region_t *old_mmap = p->mmap;
    p->pgtbl = new_pgtbl;
    p->tf = new_tf;
    p->heap_floor = heap_start;
    p->heap_top = heap_start;
    p->ustack_npage = 1;
    p->mmap = NULL;
    p->mmap_mode = MEMVIEW_RESET;
    set_exec_name(p, path);
    p->reported_unknown = false; // 仅在成功替换程序后重置诊断额度

    uvm_destroy_pgtbl(old_pgtbl);
    pmem_free((uint64)old_tf, true);
    while (old_mmap != NULL) {
        mmap_region_t *next = old_mmap->next;
        mmap_region_free(old_mmap);
        old_mmap = next;
    }
    return argc;

file_error:
    inode_unlock(ip);
    inode_put(ip);
bad_image:
    if (new_pgtbl != NULL)
        uvm_destroy_pgtbl(new_pgtbl);
    if (new_tf != NULL)
        pmem_free((uint64)new_tf, true);
    return -1;
}
