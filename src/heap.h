/*
 * Bharat OS - kernel heap arena (Stage 4 1/6).
 *
 * The backing store for the kernel heap: a dedicated higher-half virtual
 * window that grows on demand. This milestone provides only the arena and its
 * growth path - it pulls 4 KiB frames from the PMM (pmm_alloc_frame) and maps
 * them through the VMM (map_page) to extend a contiguous, writable region.
 *
 * There is no kmalloc/kfree, no free list, and no per-block metadata yet; that
 * is Stage 4 (2/6+). Everything dynamic in the kernel will eventually carve out
 * of this arena, exactly as the PMM/VMM stand underneath it.
 *
 * Layout:  [HEAP_BASE, heap_brk())   committed - mapped, writable, NX
 *          [heap_brk(), HEAP_LIMIT)  reserved VA - not yet backed
 */
#ifndef BHARAT_HEAP_H
#define BHARAT_HEAP_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "vmm.h"   /* virt_addr_t */

/* Dedicated heap VA window. HEAP_BASE lands in PML4 slot 384 - distinct from
 * the HHDM (256), the VMM scratch VA (510), and the kernel image (511) - so the
 * arena can never overlap a mapping the kernel already depends on. heap_init()
 * asserts the window is clear before growing into it. */
#define HEAP_BASE       0xFFFFC00000000000ull
#define HEAP_MAX_BYTES  (256ull * 1024 * 1024)        /* 256 MiB VA cap        */
#define HEAP_LIMIT      (HEAP_BASE + HEAP_MAX_BYTES)

/* Reserve the heap window and confirm it is currently unmapped. Records the
 * arena bounds (brk = base, i.e. empty) and logs them. Panics if HEAP_BASE is
 * already mapped. Call once, after the VMM owns CR3 (vmm_adopt_kernel_pml4). */
void heap_init(void);

/* Extend the committed arena by `pages` 4 KiB frames: for each page, allocate a
 * physical frame and map it writable+NX at the current break, then advance the
 * break. Returns true on full success; on PMM exhaustion or hitting HEAP_LIMIT
 * it rolls back every page added by this call (so [base,brk) stays fully mapped
 * and no frame leaks) and returns false. pages == 0 is a no-op success. */
bool heap_grow(size_t pages);

/* Basic arena stats (no block-level accounting yet). */
virt_addr_t heap_base(void);      /* HEAP_BASE                                 */
virt_addr_t heap_brk(void);       /* first unmapped byte above the arena       */
virt_addr_t heap_limit(void);     /* HEAP_LIMIT                                */
size_t      heap_committed(void); /* mapped bytes: brk - base                  */

/* Boot self-test: grow the arena by several pages, confirm brk advanced
 * exactly, write through each new page and prove it via translate_page() plus
 * the HHDM view of the backing frame, and confirm a write straddling a page
 * boundary succeeds. Serial marker per step; panics on any failure. */
void heap_selftest(void);

/* ------------------------------------------------------------------------- */
/* Stage 4 (2/6 + 3/6): first-fit free-list allocator with coalescing        */
/* ------------------------------------------------------------------------- */

/* Allocate `size` bytes from the kernel heap, 16-byte aligned. First-fit over a
 * doubly-linked free list; an oversized free block is split when the remainder
 * can hold another usable block. When no free block satisfies the request the
 * arena is extended via heap_grow() and the new space is retried. Returns NULL
 * only on out-of-memory (heap_grow failed / window exhausted). size == 0 is
 * rounded up to the 16-byte minimum so every call yields a distinct pointer. */
void *kmalloc(size_t size);

/* Stage 4 (3/6): return a block obtained from kmalloc() to the free list and
 * coalesce it with its previous and/or next neighbour when those are free.
 * free(NULL) is a no-op. Panics on a double free, a misaligned or out-of-arena
 * pointer, or any header/footer magic mismatch (corruption). */
void kfree(void *ptr);

/* Number of times kmalloc() has extended the arena via heap_grow(). Lets the
 * self-tests confirm that automatic growth actually fired. */
size_t kmalloc_grow_count(void);

/* Boot self-test: allocate many sizes, assert the pointers are unique,
 * 16-aligned and writable, allocate enough to force heap expansion, confirm
 * heap_grow() was invoked, and verify earlier allocations survive the
 * expansion. Serial marker per step; panics on any failure. */
void kmalloc_selftest(void);

/* Boot self-test for kfree(): confirm a freed block is reused, that freeing
 * adjacent blocks coalesces them into one larger block, that a stress run of
 * alloc/free cycles neither corrupts nor leaks, and that the arena still grows
 * on demand after frees. Serial marker per step; panics on any failure. */
void kfree_selftest(void);

/* Negative test, only invoked in a -DHEAP_DOUBLE_FREE_TEST build: free the same
 * pointer twice to prove kfree()'s double-free detection panics. Never called
 * in a normal boot. */
void heap_double_free_demo(void);

/* ------------------------------------------------------------------------- */
/* Stage 4 (4/6): allocator diagnostics + introspection                       */
/* ------------------------------------------------------------------------- */

/* A consistent snapshot of allocator state, filled by heap_stats(). All byte
 * counts are payload (user-visible) bytes except where noted; the per-block
 * header+footer is reported separately as overhead. */
typedef struct heap_stats {
    /* Arena (backing store). */
    size_t arena_committed;   /* mapped bytes: heap_brk() - heap_base()        */
    size_t arena_limit;       /* HEAP_MAX_BYTES (reserved VA window)           */
    size_t grow_calls;        /* times kmalloc() extended the arena            */

    /* Live + lifetime accounting. */
    size_t live_blocks;       /* allocations currently outstanding             */
    size_t live_payload;      /* payload bytes currently handed out            */
    size_t total_allocs;      /* lifetime successful kmalloc() calls           */
    size_t total_frees;       /* lifetime kfree() of a real block              */

    /* Free list + fragmentation (computed by walking the free list). */
    size_t   free_blocks;     /* blocks currently on the free list             */
    size_t   free_bytes;      /* total free payload capacity                   */
    size_t   largest_free;    /* largest single free payload (== largest_free_block) */
    size_t   overhead_bytes;  /* per-block metadata across all tiled blocks     */
    unsigned frag_pct;        /* 100*(1 - largest_free/free_bytes), 0 when free_bytes==0 */
} heap_stats_t;

/* Fill *out with a coherent snapshot of allocator state. Walks the free list
 * (O(free blocks)) for the fragmentation figures; the rest are O(1) counters.
 * Panics on free-list magic corruption. NULL out is a no-op. */
void heap_stats(heap_stats_t *out);

/* Largest payload a single current free block can satisfy without growing the
 * arena (0 if the free list is empty). A kmalloc() of this size reuses an
 * existing block; one byte more forces heap_grow(). */
size_t largest_free_block(void);

/* Full integrity walk of the committed arena: every block's header/footer
 * magic and mirrored size, contiguous tiling that exactly spans the arena, the
 * no-adjacent-free-blocks (coalescing) invariant, and agreement between the
 * free-list length / used-block counter and what the walk finds. Returns true
 * when fully consistent; on the first inconsistency it logs the detail and
 * returns false (it does NOT panic - it is the introspection probe, distinct
 * from the allocator's own fatal magic checks). */
bool heap_check(void);

/* Dump the arena to the serial console: a header, one line per block (address,
 * FREE/USED, total + payload, capped so a busy heap can't flood the log), then
 * a stats + lifetime summary. Read-only; safe to call any time. */
void heap_dump(void);

/* Boot self-test: confirm heap_check() passes after the earlier heap tests,
 * that heap_stats() is internally consistent, that largest_free_block() is
 * reusable without growth, and that a kmalloc()/kfree() pair moves the live and
 * lifetime counters as expected. Emits a heap_dump() for the log. Serial marker
 * per step; panics on any failure. */
void heap_diag_selftest(void);

/* Negative test, only invoked in a -DHEAP_CORRUPT_TEST build: smash a live
 * block's magic and confirm heap_check() detects it (returns false). Panics
 * either way - the heap is knowingly corrupt afterwards. Never called in a
 * normal boot. */
void heap_corrupt_demo(void);

#endif /* BHARAT_HEAP_H */
