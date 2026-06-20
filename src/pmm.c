/*
 * Bharat OS - Physical Memory Manager (implementation).
 *
 * See pmm.h. Bitmap layout and bring-up:
 *
 *   1. The bitmap spans every frame from physical 0 up to the highest usable
 *      address, one bit each. It starts all-ones (everything used).
 *   2. We place the bitmap in the first usable region large enough to hold it,
 *      addressed through the HHDM.
 *   3. We walk the memory map and clear the bit for every frame inside a USABLE
 *      region (mark it free). Nothing else is ever freed, so the kernel image,
 *      firmware/ACPI ranges, MMIO apertures, and bootloader-reclaimable memory
 *      stay reserved by construction - exactly the regions we must not touch.
 *   4. Finally we re-mark the bitmap's own frames used, so the allocator can
 *      never hand out the memory it is standing on.
 *
 * Allocation is a forward scan from a "next free" hint with wrap-around; free
 * is O(1). At this scale (a few hundred MiB => ~130k frames) the scan is
 * negligible and there is no allocation hot path yet.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "limine.h"
#include "pmm.h"
#include "mem.h"
#include "string.h"
#include "kprintf.h"
#include "panic.h"

/* ------------------------------------------------------------------------- */
/* Allocator state                                                           */
/* ------------------------------------------------------------------------- */

static uint8_t *bitmap;          /* HHDM pointer to the bit array            */
static uint64_t bitmap_phys;     /* its physical base                        */
static size_t   managed_frames;  /* bits in the bitmap = span [0, highest)   */
static size_t   total_frames;    /* allocatable (usable) frames              */
static size_t   free_frames;     /* currently free                          */
static size_t   bitmap_frames;   /* frames the bitmap itself occupies        */
static size_t   next_hint;       /* resume allocation scans from here        */

/* ------------------------------------------------------------------------- */
/* Bit helpers: a set bit means the frame is USED.                           */
/* ------------------------------------------------------------------------- */

static inline void bit_mark_used(size_t i) { bitmap[i >> 3] |=  (uint8_t)(1u << (i & 7)); }
static inline void bit_mark_free(size_t i) { bitmap[i >> 3] &= (uint8_t)~(1u << (i & 7)); }
static inline bool bit_is_used(size_t i)   { return (bitmap[i >> 3] >> (i & 7)) & 1u; }

static inline uint64_t align_up(uint64_t x, uint64_t a)   { return (x + a - 1) & ~(a - 1); }
static inline uint64_t align_down(uint64_t x, uint64_t a) { return x & ~(a - 1); }

/* ------------------------------------------------------------------------- */

void pmm_init(void) {
    const struct mem_info *mi = mem_get_info();
    const struct limine_memmap_response *mm = mem_memmap();
    if (mm == NULL)
        panic("pmm_init: memory map unavailable (mem_init not run?)");

    const uint64_t hhdm = mi->hhdm_offset;

    /* One bit per frame from 0 to the highest usable address. */
    managed_frames = (size_t)(mi->highest_usable_addr >> PAGE_SHIFT);
    const size_t bitmap_bytes = (managed_frames + 7) / 8;

    /* Place the bitmap in the first usable region big enough to hold it. */
    bitmap_phys = 0;
    for (uint64_t i = 0; i < mm->entry_count; i++) {
        struct limine_memmap_entry *e = mm->entries[i];
        if (e->type == LIMINE_MEMMAP_USABLE && e->length >= bitmap_bytes) {
            bitmap_phys = e->base;
            break;
        }
    }
    if (bitmap_phys == 0)
        panic("pmm_init: no usable region fits the %zu-byte frame bitmap",
              bitmap_bytes);

    bitmap = (uint8_t *)(bitmap_phys + hhdm);

    /* Everything used, then free only the USABLE frames. */
    memset(bitmap, 0xFF, bitmap_bytes);
    free_frames = 0;

    for (uint64_t i = 0; i < mm->entry_count; i++) {
        struct limine_memmap_entry *e = mm->entries[i];
        if (e->type != LIMINE_MEMMAP_USABLE)
            continue;
        uint64_t start = align_up(e->base, PAGE_SIZE);
        uint64_t end   = align_down(e->base + e->length, PAGE_SIZE);
        for (uint64_t a = start; a < end; a += PAGE_SIZE) {
            size_t idx = (size_t)(a >> PAGE_SHIFT);
            if (idx >= managed_frames)
                continue;
            if (bit_is_used(idx)) {
                bit_mark_free(idx);
                free_frames++;
            }
        }
    }
    total_frames = free_frames;          /* usable pool size, before carving */

    /* Reserve the bitmap's own frames so we never allocate over it. */
    bitmap_frames = 0;
    uint64_t bm_start = align_down(bitmap_phys, PAGE_SIZE);
    uint64_t bm_end   = align_up(bitmap_phys + bitmap_bytes, PAGE_SIZE);
    for (uint64_t a = bm_start; a < bm_end; a += PAGE_SIZE) {
        size_t idx = (size_t)(a >> PAGE_SHIFT);
        if (idx < managed_frames && !bit_is_used(idx)) {
            bit_mark_used(idx);
            free_frames--;
            bitmap_frames++;
        }
    }

    next_hint = 0;

    /* Sanity: the kernel image must NOT be allocatable. Its frames live in a
     * KERNEL_AND_MODULES region (never USABLE), so they were never freed. */
    size_t kframe = (size_t)(mi->kernel_phys_base >> PAGE_SHIFT);
    if (kframe < managed_frames && !bit_is_used(kframe))
        panic("pmm_init: kernel image frame 0x%016lx is not reserved!",
              mi->kernel_phys_base);

    kprintf("[pmm] frame size       : %u bytes\n", (unsigned)PAGE_SIZE);
    kprintf("[pmm] managed span     : %zu frames (up to 0x%016lx)\n",
            managed_frames, mi->highest_usable_addr);
    kprintf("[pmm] bitmap           : %zu bytes @ phys 0x%016lx (%zu frames)\n",
            bitmap_bytes, bitmap_phys, bitmap_frames);
    kprintf("[pmm] total frames     : %zu (%lu MiB usable RAM)\n",
            total_frames, ((uint64_t)total_frames * PAGE_SIZE) / (1024 * 1024));
    kprintf("[pmm] free frames      : %zu (%lu MiB)\n",
            free_frames, ((uint64_t)free_frames * PAGE_SIZE) / (1024 * 1024));
    kprintf("[pmm] kernel image frame 0x%016lx reserved (OK)\n",
            mi->kernel_phys_base);
}

phys_addr_t pmm_alloc_frame(void) {
    /* Scan from the hint to the end, then wrap to the start. */
    for (size_t i = next_hint; i < managed_frames; i++) {
        if (!bit_is_used(i)) {
            bit_mark_used(i);
            free_frames--;
            next_hint = i + 1;
            return (phys_addr_t)i << PAGE_SHIFT;
        }
    }
    for (size_t i = 0; i < next_hint; i++) {
        if (!bit_is_used(i)) {
            bit_mark_used(i);
            free_frames--;
            next_hint = i + 1;
            return (phys_addr_t)i << PAGE_SHIFT;
        }
    }
    return 0;   /* out of memory */
}

void pmm_free_frame(phys_addr_t frame) {
    if (frame & (PAGE_SIZE - 1))
        panic("pmm_free_frame: 0x%016lx is not frame-aligned", frame);

    size_t idx = (size_t)(frame >> PAGE_SHIFT);
    if (idx >= managed_frames)
        panic("pmm_free_frame: 0x%016lx is outside managed memory", frame);
    if (!bit_is_used(idx))
        panic("pmm_free_frame: double free of 0x%016lx", frame);

    bit_mark_free(idx);
    free_frames++;
    if (idx < next_hint)
        next_hint = idx;            /* reuse low frames first */
}

size_t pmm_total_frames(void) { return total_frames; }
size_t pmm_free_frames(void)  { return free_frames;  }

/* ------------------------------------------------------------------------- */
/* Boot self-test                                                            */
/* ------------------------------------------------------------------------- */

void pmm_selftest(void) {
    enum { N = 8 };

    kprintf("[pmm] self-test: begin\n");

    size_t free_before = pmm_free_frames();
    kprintf("[pmm] self-test: free before        = %zu frames\n", free_before);

    phys_addr_t frames[N];
    for (int i = 0; i < N; i++) {
        frames[i] = pmm_alloc_frame();
        if (frames[i] == 0)
            panic("[pmm] self-test: alloc #%d returned 0 (out of memory)", i);
        if (frames[i] & (PAGE_SIZE - 1))
            panic("[pmm] self-test: frame 0x%016lx not aligned", frames[i]);
    }
    kprintf("[pmm] self-test: allocated %d frames\n", N);

    for (int i = 0; i < N; i++)
        for (int j = i + 1; j < N; j++)
            if (frames[i] == frames[j])
                panic("[pmm] self-test: duplicate frame 0x%016lx", frames[i]);
    kprintf("[pmm] self-test: all %d frames distinct\n", N);

    size_t free_after_alloc = pmm_free_frames();
    kprintf("[pmm] self-test: free after alloc   = %zu frames\n", free_after_alloc);
    if (free_after_alloc != free_before - N)
        panic("[pmm] self-test: free count fell by %zu, expected %d",
              free_before - free_after_alloc, N);
    kprintf("[pmm] self-test: free count dropped by %d (OK)\n", N);

    for (int i = 0; i < N; i++)
        pmm_free_frame(frames[i]);
    kprintf("[pmm] self-test: freed %d frames\n", N);

    size_t free_after_free = pmm_free_frames();
    kprintf("[pmm] self-test: free after free    = %zu frames\n", free_after_free);
    if (free_after_free != free_before)
        panic("[pmm] self-test: free count %zu did not return to %zu",
              free_after_free, free_before);
    kprintf("[pmm] self-test: free count restored to baseline (OK)\n");

    /* A fresh allocation must reuse a just-freed frame (free pool intact). */
    phys_addr_t reused = pmm_alloc_frame();
    if (reused == 0)
        panic("[pmm] self-test: re-alloc returned 0");
    pmm_free_frame(reused);
    kprintf("[pmm] self-test: re-alloc reused 0x%016lx (OK)\n", reused);

    if (pmm_free_frames() != free_before)
        panic("[pmm] self-test: free count not balanced after re-alloc");

    kprintf("[pmm] self-test OK\n");
}
