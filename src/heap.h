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

#endif /* BHARAT_HEAP_H */
