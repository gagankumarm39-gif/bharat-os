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
