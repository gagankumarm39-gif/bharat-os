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
/* Stage 4 (2/6 + 3/6): first-fit free-list allocator with coalescing        */
/*                                                                           */
/* Blocks tile the committed arena contiguously with boundary tags: a header   */
/* at the front and a footer mirror at the back. `total` is the whole block     */
/* size (header + payload + footer), so the next block sits at (block + total)  */
/* and the previous block is reached via the footer just before a header. Free  */
/* blocks are threaded on a doubly-linked list. kmalloc() is first-fit with     */
/* splitting; kfree() reinserts the block and coalesces with the previous and   */
/* next neighbours when they are free. A magic canary in every header and       */
/* footer catches corruption, double frees, and invalid pointers.              */
/* ------------------------------------------------------------------------- */

#define HEAP_ALIGN   16u
#define BLOCK_MAGIC  0x426C6B21u   /* "Blk!" - corruption canary               */

typedef struct block {
    size_t         total;   /* whole block size: header + payload + footer     */
    struct block  *next;    /* free-list links (meaningful only while free)    */
    struct block  *prev;
    uint32_t       free;    /* 1 = free, 0 = in use                            */
    uint32_t       magic;   /* BLOCK_MAGIC; mismatch => corruption             */
} block_t;

/* Footer mirror at the tail of every block: lets kfree() step back to the
 * previous block in O(1) for backward coalescing, and double-checks integrity. */
typedef struct footer {
    size_t    total;        /* mirrors block.total                            */
    uint32_t  magic;        /* BLOCK_MAGIC                                     */
    uint32_t  _pad;         /* keep the footer a 16-aligned size              */
} footer_t;

/* Header and footer must be alignment multiples so that, with 16-aligned block
 * starts, every payload AND every following block is 16-aligned too. */
_Static_assert(sizeof(block_t)  % HEAP_ALIGN == 0, "block header must be 16-aligned");
_Static_assert(sizeof(footer_t) % HEAP_ALIGN == 0, "block footer must be 16-aligned");

#define HDR_SIZE   (sizeof(block_t))
#define FTR_SIZE   (sizeof(footer_t))
#define OVERHEAD   (HDR_SIZE + FTR_SIZE)              /* per-block metadata      */
#define MIN_BLOCK  (OVERHEAD + HEAP_ALIGN)            /* smallest standalone blk */

static block_t   *free_head;       /* head of the doubly-linked free list      */
static virt_addr_t arena_lo;       /* address of the first block (tiling start) */
static size_t     kmalloc_grows;   /* # of heap_grow() calls kmalloc made      */
static size_t     used_bytes;      /* payload bytes currently handed out       */
static size_t     used_blocks;     /* live allocations                         */
static size_t     total_allocs;    /* lifetime successful kmalloc() calls      */
static size_t     total_frees;     /* lifetime kfree() of a real block         */

static inline size_t align_up_sz(size_t x, size_t a) {
    return (x + a - 1) & ~(a - 1);
}

static inline void    *payload_of(block_t *b) { return (uint8_t *)b + HDR_SIZE; }
static inline block_t *block_of(void *p)      { return (block_t *)((uint8_t *)p - HDR_SIZE); }
static inline footer_t *footer_of(block_t *b) {
    return (footer_t *)((uint8_t *)b + b->total - FTR_SIZE);
}

/* Stamp (or refresh) a block's footer after its total changes. */
static void set_footer(block_t *b) {
    footer_t *f = footer_of(b);
    f->total = b->total;
    f->magic = BLOCK_MAGIC;
    f->_pad  = 0;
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

/* Physical neighbour above b, or NULL if b is the last block in the arena. */
static block_t *next_block(block_t *b) {
    virt_addr_t end = (virt_addr_t)(uintptr_t)((uint8_t *)b + b->total);
    if (end >= heap_brk())
        return NULL;
    block_t *nx = (block_t *)(uintptr_t)end;
    if (nx->magic != BLOCK_MAGIC)
        panic("heap: next-block magic bad at %p (0x%08x)", (void *)nx, nx->magic);
    return nx;
}

/* Physical neighbour below b, or NULL if b is the first block in the arena. */
static block_t *prev_block(block_t *b) {
    if ((uintptr_t)b <= (uintptr_t)arena_lo)
        return NULL;
    footer_t *pf = (footer_t *)((uint8_t *)b - FTR_SIZE);
    if (pf->magic != BLOCK_MAGIC)
        panic("heap: prev-footer magic bad at %p (0x%08x)", (void *)pf, pf->magic);
    block_t *pv = (block_t *)((uint8_t *)b - pf->total);
    if (pv->magic != BLOCK_MAGIC)
        panic("heap: prev-block magic bad at %p (0x%08x)", (void *)pv, pv->magic);
    return pv;
}

/* Extend the arena by enough pages to hold a block of `total_need` bytes, wrap
 * the new region in a single free block, and return it (already on the free
 * list). Returns NULL if heap_grow() fails. */
static block_t *heap_extend(size_t total_need) {
    size_t pages = (total_need + PAGE_SIZE - 1) / PAGE_SIZE;

    virt_addr_t old_brk = heap_brk();
    if (!heap_grow(pages))
        return NULL;
    kmalloc_grows++;
    virt_addr_t new_brk = heap_brk();

    block_t *b = (block_t *)(uintptr_t)old_brk;
    b->total = (size_t)(new_brk - old_brk);
    b->magic = BLOCK_MAGIC;
    set_footer(b);
    fl_insert(b);                 /* sets b->free = 1                          */
    if (arena_lo == 0)
        arena_lo = old_brk;
    return b;
}

void *kmalloc(size_t size) {
    if (size == 0)
        size = HEAP_ALIGN;
    size_t need = align_up_sz(size, HEAP_ALIGN);
    size_t want = OVERHEAD + need;             /* total block size required     */

    /* First-fit: earliest free block whose total can hold the request. */
    block_t *b = NULL;
    for (block_t *c = free_head; c != NULL; c = c->next) {
        if (c->magic != BLOCK_MAGIC)
            panic("kmalloc: free-list corruption at %p (0x%08x)", (void *)c, c->magic);
        if (c->total >= want) {
            b = c;
            break;
        }
    }

    /* Nothing fits - grow the arena and use the fresh block. */
    if (b == NULL) {
        b = heap_extend(want);
        if (b == NULL)
            return NULL;          /* out of memory                            */
    }

    /* Split when the leftover can stand on its own as a usable block. */
    if (b->total >= want + MIN_BLOCK) {
        size_t rem_total = b->total - want;
        fl_remove(b);
        b->total = want;
        set_footer(b);

        block_t *rem = (block_t *)((uint8_t *)b + want);
        rem->total = rem_total;
        rem->magic = BLOCK_MAGIC;
        set_footer(rem);
        fl_insert(rem);           /* leftover stays free                       */
    } else {
        fl_remove(b);             /* claim the whole block                     */
    }

    used_bytes += b->total - OVERHEAD;
    used_blocks++;
    total_allocs++;
    return payload_of(b);
}

void kfree(void *ptr) {
    if (ptr == NULL)
        return;                   /* free(NULL) is a no-op                     */

    /* Invalid-pointer detection: must be 16-aligned and inside the arena. */
    uintptr_t up = (uintptr_t)ptr;
    if (up & (HEAP_ALIGN - 1))
        panic("kfree: misaligned pointer %p", ptr);
    if (up < (uintptr_t)arena_lo + HDR_SIZE || up >= (uintptr_t)heap_brk())
        panic("kfree: pointer %p outside the heap arena", ptr);

    block_t *b = block_of(ptr);
    if (b->magic != BLOCK_MAGIC)
        panic("kfree: bad header magic at %p (0x%08x) - invalid pointer",
              (void *)b, b->magic);
    footer_t *f = footer_of(b);
    if ((uintptr_t)f + FTR_SIZE > (uintptr_t)heap_brk() ||
        f->magic != BLOCK_MAGIC || f->total != b->total)
        panic("kfree: corrupt block at %p (footer mismatch)", (void *)b);

    /* Double-free detection. */
    if (b->free)
        panic("kfree: double free of %p", ptr);

    used_bytes -= b->total - OVERHEAD;
    used_blocks--;
    total_frees++;

    /* Coalesce forward: absorb the next block if it is free. */
    block_t *nx = next_block(b);
    if (nx != NULL && nx->free) {
        fl_remove(nx);
        b->total += nx->total;
    }
    /* Coalesce backward: merge into the previous block if it is free. */
    block_t *pv = prev_block(b);
    if (pv != NULL && pv->free) {
        fl_remove(pv);
        pv->total += b->total;
        b = pv;
    }

    set_footer(b);
    b->magic = BLOCK_MAGIC;
    fl_insert(b);                 /* single insert of the (merged) free block  */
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

void kfree_selftest(void) {
    kprintf("[kfree] self-test: begin\n");

    /* --- Reuse: free a middle block; a smaller alloc must reclaim its space.
     *     A and C stay allocated so the freed B cannot coalesce away. */
    void *A = kmalloc(256);
    void *B = kmalloc(256);
    void *C = kmalloc(256);
    if (A == NULL || B == NULL || C == NULL)
        panic("[kfree] self-test: reuse setup alloc failed");
    fill_bytes(A, 256, 0xA1);
    fill_bytes(B, 256, 0xB2);
    fill_bytes(C, 256, 0xC3);

    kfree(B);
    void *D = kmalloc(128);               /* smaller; first-fit must reuse B    */
    if (D != B)
        panic("[kfree] self-test: reuse failed (D %p != freed B %p)", D, B);
    if (!check_bytes(A, 256, 0xA1) || !check_bytes(C, 256, 0xC3))
        panic("[kfree] self-test: neighbours corrupted by free/reuse");
    kprintf("[kfree] self-test: reuse - %p reclaimed freed block %p\n", D, B);

    /* --- Coalescing: carve four adjacent blocks from a freshly-freed region.
     *     Freeing one big chunk and re-allocating gives a contiguous run, since
     *     each split re-inserts its remainder at the free-list head. W is a
     *     used right-hand wall so the merged size is exactly the three blocks. */
    void *chunk = kmalloc(4 * 256 + 1024);
    if (chunk == NULL)
        panic("[kfree] self-test: coalesce chunk alloc failed");
    kfree(chunk);                         /* large free block now at the head   */

    void *xp = kmalloc(256);
    void *yp = kmalloc(256);
    void *zp = kmalloc(256);
    void *wp = kmalloc(256);              /* right wall - stays allocated        */
    if (xp == NULL || yp == NULL || zp == NULL || wp == NULL)
        panic("[kfree] self-test: coalesce block alloc failed");

    block_t *bx = block_of(xp), *by = block_of(yp), *bz = block_of(zp);
    if ((uint8_t *)by != (uint8_t *)bx + bx->total ||
        (uint8_t *)bz != (uint8_t *)by + by->total)
        panic("[kfree] self-test: coalesce blocks are not adjacent");
    size_t merged_expect = bx->total + by->total + bz->total;

    kfree(xp);                            /* free left ...                      */
    kfree(zp);                            /* ... and right (blocked by W) ...   */
    kfree(yp);                            /* ... then middle: merge both sides  */
    if (!bx->free)
        panic("[kfree] self-test: coalesced block is not marked free");
    if (bx->total != merged_expect)
        panic("[kfree] self-test: coalesce total %zu != expected %zu",
              bx->total, merged_expect);
    kprintf("[kfree] self-test: coalesce - 3 adjacent blocks merged into one "
            "(%zu bytes)\n", bx->total);

    /* --- Stress: many alloc/free cycles. Each live payload is tagged and
     *     re-verified before free; the live-block count must return to its
     *     baseline so no allocation leaks. */
    enum { SLOTS = 32, ITERS = 4000 };
    static void   *slot[SLOTS];
    static size_t  slen[SLOTS];
    static uint8_t stag[SLOTS];

    size_t   live_before = used_blocks;
    uint32_t rng = 0x9E3779B9u;
    for (int it = 0; it < ITERS; it++) {
        rng = rng * 1664525u + 1013904223u;
        int s = (int)((rng >> 8) % SLOTS);
        if (slot[s] == NULL) {
            size_t sz = 16 + (size_t)((rng >> 3) % 700);
            slot[s] = kmalloc(sz);
            if (slot[s] == NULL)
                panic("[kfree] self-test: stress kmalloc(%zu) OOM", sz);
            slen[s] = sz;
            stag[s] = (uint8_t)(rng >> 1);
            fill_bytes(slot[s], sz, stag[s]);
        } else {
            if (!check_bytes(slot[s], slen[s], stag[s]))
                panic("[kfree] self-test: stress corruption in slot %d", s);
            kfree(slot[s]);
            slot[s] = NULL;
        }
    }
    for (int s = 0; s < SLOTS; s++) {
        if (slot[s] != NULL) {
            if (!check_bytes(slot[s], slen[s], stag[s]))
                panic("[kfree] self-test: stress corruption draining slot %d", s);
            kfree(slot[s]);
            slot[s] = NULL;
        }
    }
    if (used_blocks != live_before)
        panic("[kfree] self-test: stress leaked %zu blocks",
              used_blocks - live_before);
    kprintf("[kfree] self-test: stress %d cycles, no corruption, no leak\n", ITERS);

    /* --- Expansion still works after frees/coalescing: ask for more than any
     *     free block holds, so the arena must grow to satisfy it. */
    size_t want_big = largest_free_block() + PAGE_SIZE;
    size_t grows_before = kmalloc_grow_count();
    void *big = kmalloc(want_big);
    if (big == NULL)
        panic("[kfree] self-test: post-free expansion alloc failed");
    if (kmalloc_grow_count() <= grows_before)
        panic("[kfree] self-test: expansion did not grow the arena");
    fill_bytes(big, want_big, 0x5A);
    kfree(big);
    kprintf("[kfree] self-test: expansion still works (heap_grow invoked)\n");

    kprintf("[kfree] self-test OK\n");
}

/* Negative test (built with -DHEAP_DOUBLE_FREE_TEST, kept out of normal boot):
 * free the same pointer twice. kfree() must panic on the second call; the
 * trailing panic only fires if detection silently failed. */
void heap_double_free_demo(void) {
    void *p = kmalloc(64);
    kprintf("[kfree] negative test: freeing %p twice (expect panic)\n", p);
    kfree(p);
    kfree(p);
    panic("[kfree] negative test: double free was NOT detected");
}

/* ------------------------------------------------------------------------- */
/* Stage 4 (4/6): allocator diagnostics + introspection                       */
/*                                                                           */
/* These are read-only probes over the same boundary-tagged tiling the        */
/* allocator maintains. The tiled region is [arena_lo, brk): the first 4 KiB  */
/* frames the arena self-test grew sit below arena_lo and are not blocks, so   */
/* every walk starts at arena_lo, not HEAP_BASE.                              */
/* ------------------------------------------------------------------------- */

size_t largest_free_block(void) {
    size_t best = 0;
    for (block_t *c = free_head; c != NULL; c = c->next) {
        if (c->magic != BLOCK_MAGIC)
            panic("heap: free-list corruption at %p (0x%08x)", (void *)c, c->magic);
        size_t cap = c->total - OVERHEAD;
        if (cap > best)
            best = cap;
    }
    return best;
}

void heap_stats(heap_stats_t *out) {
    if (out == NULL)
        return;

    size_t free_blocks = 0, free_bytes = 0, largest = 0;
    for (block_t *c = free_head; c != NULL; c = c->next) {
        if (c->magic != BLOCK_MAGIC)
            panic("heap_stats: free-list corruption at %p (0x%08x)",
                  (void *)c, c->magic);
        size_t cap = c->total - OVERHEAD;
        free_blocks++;
        free_bytes += cap;
        if (cap > largest)
            largest = cap;
    }

    out->arena_committed = heap_committed();
    out->arena_limit     = HEAP_MAX_BYTES;
    out->grow_calls      = kmalloc_grows;
    out->live_blocks     = used_blocks;
    out->live_payload    = used_bytes;
    out->total_allocs    = total_allocs;
    out->total_frees     = total_frees;
    out->free_blocks     = free_blocks;
    out->free_bytes      = free_bytes;
    out->largest_free    = largest;
    /* Every tiled block - free or used - carries one header + one footer. */
    out->overhead_bytes  = (used_blocks + free_blocks) * OVERHEAD;
    /* Scatter of free space: 0% when one block holds all of it, ->100% as the
     * same free bytes break into ever-smaller pieces. */
    out->frag_pct = free_bytes ? (unsigned)(100 - (largest * 100) / free_bytes)
                               : 0;
}

bool heap_check(void) {
    if (arena_lo == 0)
        return true;                          /* no blocks tiled yet           */

    const virt_addr_t brk = heap_brk();
    size_t walk_free = 0, walk_used = 0, sum_total = 0;
    bool prev_free = false;

    block_t *b = (block_t *)(uintptr_t)arena_lo;
    while ((virt_addr_t)(uintptr_t)b < brk) {
        if (b->magic != BLOCK_MAGIC) {
            kprintf("[heapdiag] CORRUPT: block %p bad header magic 0x%08x\n",
                    (void *)b, b->magic);
            return false;
        }
        if (b->total < MIN_BLOCK || (b->total & (HEAP_ALIGN - 1))) {
            kprintf("[heapdiag] CORRUPT: block %p invalid total %zu\n",
                    (void *)b, b->total);
            return false;
        }
        if ((virt_addr_t)(uintptr_t)((uint8_t *)b + b->total) > brk) {
            kprintf("[heapdiag] CORRUPT: block %p (total %zu) runs past brk\n",
                    (void *)b, b->total);
            return false;
        }
        footer_t *f = footer_of(b);
        if (f->magic != BLOCK_MAGIC || f->total != b->total) {
            kprintf("[heapdiag] CORRUPT: block %p footer mismatch "
                    "(magic 0x%08x, total %zu)\n", (void *)b, f->magic, f->total);
            return false;
        }
        if (b->free && prev_free) {
            kprintf("[heapdiag] CORRUPT: adjacent free blocks at %p "
                    "(coalescing invariant broken)\n", (void *)b);
            return false;
        }
        if (b->free) walk_free++; else walk_used++;
        sum_total += b->total;
        prev_free  = b->free;
        b = (block_t *)(uintptr_t)((uint8_t *)b + b->total);
    }

    if (sum_total != (size_t)(brk - arena_lo)) {
        kprintf("[heapdiag] CORRUPT: blocks tile %zu bytes, arena spans %zu\n",
                sum_total, (size_t)(brk - arena_lo));
        return false;
    }

    /* The free list must contain exactly the blocks the walk marked free. */
    size_t list_free = 0;
    for (block_t *c = free_head; c != NULL; c = c->next) {
        if (c->magic != BLOCK_MAGIC) {
            kprintf("[heapdiag] CORRUPT: free-list node %p bad magic 0x%08x\n",
                    (void *)c, c->magic);
            return false;
        }
        if (!c->free) {
            kprintf("[heapdiag] CORRUPT: free-list node %p not marked free\n",
                    (void *)c);
            return false;
        }
        list_free++;
    }
    if (list_free != walk_free) {
        kprintf("[heapdiag] CORRUPT: free list has %zu nodes, walk found %zu "
                "free blocks\n", list_free, walk_free);
        return false;
    }
    if (walk_used != used_blocks) {
        kprintf("[heapdiag] CORRUPT: walk found %zu used blocks, counter says %zu\n",
                walk_used, used_blocks);
        return false;
    }
    return true;
}

void heap_dump(void) {
    heap_stats_t s;
    heap_stats(&s);

    kprintf("[heap dump] arena 0x%016lx -> 0x%016lx (committed %zu KiB, cap %zu MiB)\n",
            (uint64_t)heap_base(), (uint64_t)heap_brk(),
            s.arena_committed / 1024, s.arena_limit / (1024 * 1024));
    kprintf("[heap dump] tiled blocks from 0x%016lx:\n", (uint64_t)arena_lo);

    enum { MAX_LINES = 32 };
    size_t shown = 0, total_blocks = 0;
    if (arena_lo != 0) {
        const virt_addr_t brk = heap_brk();
        block_t *b = (block_t *)(uintptr_t)arena_lo;
        while ((virt_addr_t)(uintptr_t)b < brk) {
            if (b->magic != BLOCK_MAGIC) {
                kprintf("[heap dump]   <corruption at %p: magic 0x%08x>\n",
                        (void *)b, b->magic);
                break;
            }
            if (shown < MAX_LINES) {
                kprintf("[heap dump]   #%zu %p %s total %zu payload %zu\n",
                        total_blocks, (void *)b, b->free ? "FREE" : "USED",
                        b->total, b->total - OVERHEAD);
                shown++;
            }
            total_blocks++;
            b = (block_t *)(uintptr_t)((uint8_t *)b + b->total);
        }
    }
    if (total_blocks > shown)
        kprintf("[heap dump]   ... %zu more block(s)\n", total_blocks - shown);

    kprintf("[heap dump] stats: %zu live / %zu free blocks, payload used %zu, "
            "free %zu, largest free %zu, frag %u%%\n",
            s.live_blocks, s.free_blocks, s.live_payload, s.free_bytes,
            s.largest_free, s.frag_pct);
    kprintf("[heap dump] lifetime: %zu allocs, %zu frees, %zu grow(s), "
            "overhead %zu bytes\n",
            s.total_allocs, s.total_frees, s.grow_calls, s.overhead_bytes);
}

void heap_diag_selftest(void) {
    kprintf("[heapdiag] self-test: begin\n");

    /* 1. Integrity: the arena must be fully consistent after the earlier heap,
     *    kmalloc and kfree self-tests. */
    if (!heap_check())
        panic("[heapdiag] self-test: heap_check() failed on a healthy arena");
    kprintf("[heapdiag] integrity walk OK\n");

    /* 2. heap_stats() must be internally coherent: the live counters agree with
     *    the allocator's, and largest_free never exceeds total free bytes. */
    heap_stats_t s;
    heap_stats(&s);
    if (s.live_blocks != used_blocks || s.live_payload != used_bytes)
        panic("[heapdiag] self-test: stats live counts disagree with allocator");
    if (s.largest_free > s.free_bytes)
        panic("[heapdiag] self-test: largest_free %zu > free_bytes %zu",
              s.largest_free, s.free_bytes);
    if (s.total_allocs < s.total_frees + s.live_blocks)
        panic("[heapdiag] self-test: lifetime alloc/free accounting inconsistent");
    kprintf("[heapdiag] stats: %zu live blocks, %zu payload, %zu free in %zu "
            "block(s), frag %u%%\n",
            s.live_blocks, s.live_payload, s.free_bytes, s.free_blocks,
            s.frag_pct);

    /* 3. largest_free_block(): a request of exactly that size must be satisfied
     *    from an existing free block, i.e. WITHOUT growing the arena. */
    size_t lf = largest_free_block();
    if (lf != s.largest_free)
        panic("[heapdiag] self-test: largest_free_block() %zu != stats %zu",
              lf, s.largest_free);
    if (lf > 0) {
        size_t grows_before = kmalloc_grow_count();
        void *p = kmalloc(lf);
        if (p == NULL)
            panic("[heapdiag] self-test: kmalloc(largest_free %zu) failed", lf);
        if (kmalloc_grow_count() != grows_before)
            panic("[heapdiag] self-test: largest-free alloc grew the arena");
        kfree(p);
        kprintf("[heapdiag] largest free block %zu bytes reused without growth\n",
                lf);
    } else {
        kprintf("[heapdiag] largest free block: 0 (free list empty)\n");
    }

    /* 4. Counter deltas across one alloc/free pair. Re-snapshot first: step 3's
     *    own alloc/free already moved the lifetime counters since step 2. */
    heap_stats(&s);
    size_t a0 = s.total_allocs, f0 = s.total_frees, live0 = s.live_blocks;
    void *q = kmalloc(123);
    if (q == NULL)
        panic("[heapdiag] self-test: probe kmalloc failed");
    heap_stats(&s);
    if (s.total_allocs != a0 + 1 || s.live_blocks != live0 + 1)
        panic("[heapdiag] self-test: alloc did not advance the counters");
    kfree(q);
    heap_stats(&s);
    if (s.total_frees != f0 + 1 || s.live_blocks != live0)
        panic("[heapdiag] self-test: free did not advance the counters");
    if (!heap_check())
        panic("[heapdiag] self-test: heap_check() failed after probe alloc/free");
    kprintf("[heapdiag] counters: alloc/free pair tracked correctly\n");

    /* 5. Snapshot of the live arena for the log. */
    heap_dump();

    kprintf("[heapdiag] self-test OK\n");
}

void heap_corrupt_demo(void) {
    void *p = kmalloc(64);
    block_t *b = block_of(p);
    kprintf("[heapdiag] negative test: smashing magic at %p (expect detection)\n",
            (void *)b);
    b->magic = 0xDEADDEADu;
    if (heap_check())
        panic("[heapdiag] negative test: corruption was NOT detected");
    panic("[heapdiag] negative test: corruption detected by heap_check (as expected)");
}
