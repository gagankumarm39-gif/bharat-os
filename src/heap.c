/*
 * Bharat OS - kernel heap arena (Stage 4 1/6, implementation).
 *
 * See heap.h. This milestone is the arena only: reserve a dedicated higher-half
 * VA window and grow it on demand, one PMM frame mapped per page. No allocator
 * lives here yet - kmalloc/kfree, the free list, and block metadata are Stage 4
 * (2/6+). The growth path is the contract the allocator will build on:
 *
 *     pmm_alloc_frame()  ->  map_page(brk, frame, WRITABLE|NX)  ->  brk += 4K
 *
 * Growth is all-or-nothing: a failed grow() rolls back every page it added, so
 * [HEAP_BASE, heap_brk) is always fully mapped and frame-leak-free.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "heap.h"
#include "pmm.h"
#include "vmm.h"
#include "mem.h"
#include "kprintf.h"
#include "panic.h"

/* ------------------------------------------------------------------------- */
/* Arena state                                                               */
/* ------------------------------------------------------------------------- */

static virt_addr_t brk;          /* first unmapped byte: [HEAP_BASE, brk) live */
static bool        initialised;  /* guards grow() before init                  */

void heap_init(void) {
    /* The heap window must be pristine: nothing the kernel already runs on may
     * live here, or grow() would clobber a live mapping. translate_page() walks
     * the kernel's own tables (post-CR3-switch) and must miss at HEAP_BASE. */
    if (translate_page(HEAP_BASE) != VMM_NO_MAPPING)
        panic("heap_init: HEAP_BASE 0x%016lx is already mapped",
              (uint64_t)HEAP_BASE);

    brk         = HEAP_BASE;     /* empty arena: brk == base                   */
    initialised = true;

    kprintf("[heap] Stage 4 (1/6): arena reserved\n");
    kprintf("[heap] base            : 0x%016lx\n", (uint64_t)HEAP_BASE);
    kprintf("[heap] limit           : 0x%016lx (%lu MiB window)\n",
            (uint64_t)HEAP_LIMIT, (uint64_t)(HEAP_MAX_BYTES / (1024 * 1024)));
    kprintf("[heap] committed       : 0 bytes (brk = base)\n");
}

bool heap_grow(size_t pages) {
    if (!initialised)
        panic("heap_grow: called before heap_init");
    if (pages == 0)
        return true;

    /* Refuse to run past the reserved window. Compare in page units so the
     * arithmetic cannot overflow the address space. */
    size_t have = (size_t)((brk - HEAP_BASE) >> PAGE_SHIFT);
    size_t cap  = (size_t)(HEAP_MAX_BYTES >> PAGE_SHIFT);
    if (pages > cap - have) {
        kprintf("[heap] grow: %zu pages exceeds window (have %zu, cap %zu)\n",
                pages, have, cap);
        return false;
    }

    virt_addr_t start = brk;     /* rollback anchor for this call              */

    for (size_t i = 0; i < pages; i++) {
        phys_addr_t frame = pmm_alloc_frame();
        if (frame == 0) {
            kprintf("[heap] grow: PMM exhausted after %zu/%zu pages; "
                    "rolling back\n", i, pages);
            goto rollback;
        }

        if (!map_page(brk, frame, PTE_WRITABLE | PTE_NX)) {
            /* Mapping failed (e.g. PMM out of memory for an intermediate page
             * table). Return this frame, then unwind the pages already added. */
            pmm_free_frame(frame);
            kprintf("[heap] grow: map_page failed at 0x%016lx after %zu/%zu "
                    "pages; rolling back\n", (uint64_t)brk, i, pages);
            goto rollback;
        }

        brk += PAGE_SIZE;
    }

    return true;

rollback:
    /* Undo every page this call mapped: unmap the leaf and free its frame, so
     * the arena returns to exactly `start` with no leaked frames. */
    while (brk > start) {
        virt_addr_t va = brk - PAGE_SIZE;
        phys_addr_t frame = translate_page(va);
        if (frame != VMM_NO_MAPPING) {
            unmap_page(va);
            pmm_free_frame(frame);
        }
        brk = va;
    }
    return false;
}

/* ------------------------------------------------------------------------- */
/* Stats                                                                     */
/* ------------------------------------------------------------------------- */

virt_addr_t heap_base(void)   { return HEAP_BASE; }
virt_addr_t heap_brk(void)    { return brk; }
virt_addr_t heap_limit(void)  { return HEAP_LIMIT; }
size_t      heap_committed(void) { return (size_t)(brk - HEAP_BASE); }

/* ------------------------------------------------------------------------- */
/* Boot self-test                                                            */
/* ------------------------------------------------------------------------- */

void heap_selftest(void) {
    enum { GROW_PAGES = 4 };
    const uint64_t hhdm = mem_get_info()->hhdm_offset;

    kprintf("[heap] self-test: begin\n");

    virt_addr_t before = heap_brk();
    if (before != HEAP_BASE)
        panic("[heap] self-test: arena not empty at start (brk 0x%016lx)",
              (uint64_t)before);

    /* 1. Grow by several pages; brk must advance by exactly that many frames. */
    if (!heap_grow(GROW_PAGES))
        panic("[heap] self-test: heap_grow(%d) failed", GROW_PAGES);
    virt_addr_t after = heap_brk();
    if (after != before + (virt_addr_t)GROW_PAGES * PAGE_SIZE)
        panic("[heap] self-test: brk = 0x%016lx, expected 0x%016lx",
              (uint64_t)after,
              (uint64_t)(before + (virt_addr_t)GROW_PAGES * PAGE_SIZE));
    kprintf("[heap] self-test: grew %d pages, brk 0x%016lx -> 0x%016lx\n",
            GROW_PAGES, (uint64_t)before, (uint64_t)after);
    kprintf("[heap] self-test: committed %zu bytes\n", heap_committed());

    /* 2. Write a distinct value into each page; prove it landed in the right
     *    physical frame via translate_page() + the HHDM view of that frame. */
    for (int i = 0; i < GROW_PAGES; i++) {
        virt_addr_t va = before + (virt_addr_t)i * PAGE_SIZE;
        uint64_t pattern = 0xC0FFEE0000000000ull + (uint64_t)i;

        volatile uint64_t *p = (volatile uint64_t *)va;
        *p = pattern;
        if (*p != pattern)
            panic("[heap] self-test: readback at 0x%016lx mismatched",
                  (uint64_t)va);

        phys_addr_t phys = translate_page(va);
        if (phys == VMM_NO_MAPPING)
            panic("[heap] self-test: page 0x%016lx not mapped", (uint64_t)va);

        volatile uint64_t *hv = (volatile uint64_t *)(phys + hhdm);
        if (*hv != pattern)
            panic("[heap] self-test: HHDM view of 0x%016lx (phys 0x%016lx) "
                  "does not match", (uint64_t)va, (uint64_t)phys);

        kprintf("[heap] self-test: page %d 0x%016lx -> phys 0x%016lx, "
                "write verified\n", i, (uint64_t)va, (uint64_t)phys);
    }

    /* 3. A write straddling a page boundary must succeed - proves the arena is
     *    virtually contiguous even though adjacent pages back distinct frames.
     *    Land the 8-byte store 4 bytes before the first boundary so half lands
     *    in each page; both pages must be mapped for the access not to fault. */
    virt_addr_t boundary = before + PAGE_SIZE;
    phys_addr_t pa_lo = translate_page(boundary - PAGE_SIZE);
    phys_addr_t pa_hi = translate_page(boundary);
    if (pa_lo == VMM_NO_MAPPING || pa_hi == VMM_NO_MAPPING)
        panic("[heap] self-test: cross-page frames not both mapped");
    volatile uint64_t *cross = (volatile uint64_t *)(boundary - 4);
    const uint64_t cross_val = 0x0123456789ABCDEFull;
    *cross = cross_val;
    if (*cross != cross_val)
        panic("[heap] self-test: cross-page write at 0x%016lx failed",
              (uint64_t)(boundary - 4));
    kprintf("[heap] self-test: cross-page write at 0x%016lx OK\n",
            (uint64_t)(boundary - 4));

    kprintf("[heap] self-test OK\n");
}

/* ------------------------------------------------------------------------- */
/* Stage 4 (2/6): first-fit free-list allocator                              */
/*                                                                           */
/* Blocks tile the committed arena contiguously. Each carries a header; the    */
/* payload follows immediately and is what kmalloc() returns. Free blocks are   */
/* threaded on a doubly-linked list via their next/prev fields; a used block's  */
/* links are cleared. `size` is the payload capacity in bytes (16-aligned), so  */
/* the next block always sits at payload_end = (block + HDR_SIZE + size).       */
/* ------------------------------------------------------------------------- */

#define HEAP_ALIGN   16u
#define BLOCK_MAGIC  0x426C6B21u   /* "Blk!" - header corruption canary        */

typedef struct block {
    size_t         size;    /* payload capacity in bytes (16-aligned)          */
    struct block  *next;    /* free-list links (meaningful only while free)    */
    struct block  *prev;
    uint32_t       free;    /* 1 = free, 0 = in use                            */
    uint32_t       magic;   /* BLOCK_MAGIC; mismatch => corruption             */
} block_t;

/* Header must be a multiple of the alignment so that, with 16-aligned block
 * starts, every returned payload is 16-aligned too. */
_Static_assert(sizeof(block_t) % HEAP_ALIGN == 0, "block header must be 16-aligned");
#define HDR_SIZE  (sizeof(block_t))

static block_t *free_head;       /* head of the doubly-linked free list        */
static size_t   kmalloc_grows;   /* # of heap_grow() calls kmalloc made        */
static size_t   used_bytes;      /* payload bytes currently handed out         */
static size_t   used_blocks;     /* live allocations                           */

static inline size_t align_up_sz(size_t x, size_t a) {
    return (x + a - 1) & ~(a - 1);
}

static void fl_insert(block_t *b) {
    b->prev = NULL;
    b->next = free_head;
    if (free_head != NULL)
        free_head->prev = b;
    free_head = b;
    b->free = 1;
}

static void fl_remove(block_t *b) {
    if (b->prev != NULL) b->prev->next = b->next;
    else                 free_head     = b->next;
    if (b->next != NULL) b->next->prev = b->prev;
    b->next = b->prev = NULL;
    b->free = 0;
}

/* Extend the arena by enough pages to hold a block with `need` payload bytes,
 * wrap the new region in a single free block, and return it (already on the
 * free list). Returns NULL if heap_grow() fails. */
static block_t *heap_extend(size_t need) {
    size_t want  = HDR_SIZE + need;
    size_t pages = (want + PAGE_SIZE - 1) / PAGE_SIZE;

    virt_addr_t old_brk = heap_brk();
    if (!heap_grow(pages))
        return NULL;
    kmalloc_grows++;
    virt_addr_t new_brk = heap_brk();

    block_t *b = (block_t *)old_brk;
    b->size  = (size_t)(new_brk - old_brk) - HDR_SIZE;
    b->magic = BLOCK_MAGIC;
    fl_insert(b);                 /* sets b->free = 1                          */
    return b;
}

void *kmalloc(size_t size) {
    if (size == 0)
        size = HEAP_ALIGN;
    size_t need = align_up_sz(size, HEAP_ALIGN);

    /* First-fit: earliest free block large enough. */
    block_t *b = NULL;
    for (block_t *c = free_head; c != NULL; c = c->next) {
        if (c->magic != BLOCK_MAGIC)
            panic("kmalloc: free-list corruption at %p (magic 0x%08x)",
                  (void *)c, c->magic);
        if (c->size >= need) {
            b = c;
            break;
        }
    }

    /* Nothing fits - grow the arena and use the fresh block. */
    if (b == NULL) {
        b = heap_extend(need);
        if (b == NULL)
            return NULL;          /* out of memory                            */
    }

    /* Split when the leftover can host another usable block (header + 16 B). */
    if (b->size >= need + HDR_SIZE + HEAP_ALIGN) {
        block_t *rem = (block_t *)((uint8_t *)b + HDR_SIZE + need);
        rem->size  = b->size - need - HDR_SIZE;
        rem->magic = BLOCK_MAGIC;
        b->size = need;
        fl_remove(b);             /* claim b                                   */
        fl_insert(rem);           /* leftover stays free                       */
    } else {
        fl_remove(b);             /* claim the whole block                     */
    }

    used_bytes += b->size;
    used_blocks++;
    return (void *)((uint8_t *)b + HDR_SIZE);
}

size_t kmalloc_grow_count(void) { return kmalloc_grows; }

/* ------------------------------------------------------------------------- */
/* Boot self-test                                                            */
/* ------------------------------------------------------------------------- */

static void fill_bytes(void *p, size_t n, uint8_t v) {
    volatile uint8_t *b = (volatile uint8_t *)p;
    for (size_t i = 0; i < n; i++)
        b[i] = v;
}

static bool check_bytes(const void *p, size_t n, uint8_t v) {
    const volatile uint8_t *b = (const volatile uint8_t *)p;
    for (size_t i = 0; i < n; i++)
        if (b[i] != v)
            return false;
    return true;
}

static bool ranges_overlap(void *a, size_t sa, void *b, size_t sb) {
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return x < y + sb && y < x + sa;
}

void kmalloc_selftest(void) {
    enum { NA = 6, NB = 64 };
    static const size_t a_sizes[NA] = { 16, 24, 64, 100, 256, 1000 };

    /* Static (.bss), not on the stack: 70 pointers + sizes would be heavy for
     * the kernel stack and this test runs once at boot. */
    static void  *ptr[NA + NB];
    static size_t len[NA + NB];

    kprintf("[kmalloc] self-test: begin\n");

    /* 1+2. Allocate several sizes; each pointer must be 16-aligned, writable,
     *      and non-overlapping with the others. */
    for (int i = 0; i < NA; i++) {
        ptr[i] = kmalloc(a_sizes[i]);
        len[i] = a_sizes[i];
        if (ptr[i] == NULL)
            panic("[kmalloc] self-test: kmalloc(%zu) returned NULL", a_sizes[i]);
        if ((uintptr_t)ptr[i] & (HEAP_ALIGN - 1))
            panic("[kmalloc] self-test: %p not 16-aligned", ptr[i]);
        fill_bytes(ptr[i], len[i], (uint8_t)(0xA0 + i));   /* prove writable    */
    }
    kprintf("[kmalloc] self-test: %d varied allocations, 16-aligned + writable\n",
            NA);

    /* 3+4. Allocate many more to force the arena to expand. Record the grow
     *      count before and after; it must rise. */
    size_t grows_before = kmalloc_grow_count();
    for (int i = 0; i < NB; i++) {
        int k = NA + i;
        ptr[k] = kmalloc(512);
        len[k] = 512;
        if (ptr[k] == NULL)
            panic("[kmalloc] self-test: expansion alloc #%d returned NULL", i);
        if ((uintptr_t)ptr[k] & (HEAP_ALIGN - 1))
            panic("[kmalloc] self-test: expansion ptr %p not 16-aligned", ptr[k]);
        fill_bytes(ptr[k], len[k], (uint8_t)(0x50 + (i & 0x0F)));
    }
    size_t grows_after = kmalloc_grow_count();
    if (grows_after <= grows_before)
        panic("[kmalloc] self-test: heap did not expand (grows %zu -> %zu)",
              grows_before, grows_after);
    kprintf("[kmalloc] self-test: forced expansion, heap_grow invoked %zu time(s)\n",
            grows_after - grows_before);

    /* Uniqueness / non-overlap across every allocation handed out. */
    for (int i = 0; i < NA + NB; i++)
        for (int j = i + 1; j < NA + NB; j++)
            if (ranges_overlap(ptr[i], len[i], ptr[j], len[j]))
                panic("[kmalloc] self-test: blocks %d (%p) and %d (%p) overlap",
                      i, ptr[i], j, ptr[j]);
    kprintf("[kmalloc] self-test: all %d allocations unique + non-overlapping\n",
            NA + NB);

    /* 5. Earlier allocations must be untouched after the expansion. */
    for (int i = 0; i < NA; i++)
        if (!check_bytes(ptr[i], len[i], (uint8_t)(0xA0 + i)))
            panic("[kmalloc] self-test: allocation %d corrupted after expansion",
                  i);
    kprintf("[kmalloc] self-test: earlier allocations intact after expansion\n");
    kprintf("[kmalloc] self-test: %zu blocks live, %zu payload bytes\n",
            used_blocks, used_bytes);

    kprintf("[kmalloc] self-test OK\n");
}
