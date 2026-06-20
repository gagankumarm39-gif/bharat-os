/*
 * Bharat OS - Physical Memory Manager (Stage 3 2/6).
 *
 * A bitmap allocator over the usable RAM reported by Limine (see mem.h). One
 * bit per 4 KiB frame: 1 = used/unavailable, 0 = free. The bitmap itself lives
 * in a usable region and is reached through the HHDM (phys + hhdm_offset), so
 * the PMM works even though the kernel runs higher-half with paging already on.
 *
 * This is the first allocator in the system - everything dynamic eventually
 * bootstraps from here. Stage 3 hands out whole physical frames only; there is
 * no virtual memory manager, page-table editing, or heap yet.
 */
#ifndef BHARAT_PMM_H
#define BHARAT_PMM_H

#include <stdint.h>
#include <stddef.h>

#define PAGE_SIZE  4096u
#define PAGE_SHIFT 12

typedef uint64_t phys_addr_t;

/* Build the bitmap from the captured memory map, mark usable RAM free, and
 * reserve the bitmap's own storage. Everything that is not a USABLE region
 * (kernel image, firmware, bootloader-reclaimable, MMIO, ...) is reserved by
 * construction. Logs the resulting frame counts. Call once, after mem_init(). */
void pmm_init(void);

/* Allocate one 4 KiB physical frame. Returns its physical base address, or 0
 * when no frame is available (frame 0 is never allocatable, so 0 is an
 * unambiguous out-of-memory sentinel). */
phys_addr_t pmm_alloc_frame(void);

/* Return a frame previously obtained from pmm_alloc_frame(). Panics on a
 * misaligned address, an out-of-range frame, or a double free. */
void pmm_free_frame(phys_addr_t frame);

/* Total number of allocatable (usable) frames the PMM manages. Constant after
 * pmm_init(); the bitmap's own frames count as used against this total. */
size_t pmm_total_frames(void);

/* Number of frames currently free. */
size_t pmm_free_frames(void);

/* Boot-time self-test: allocate several frames, assert they are distinct and
 * that the free count falls, free them, assert the free count is restored.
 * Emits a serial marker per step and panics on any failure. */
void pmm_selftest(void);

#endif /* BHARAT_PMM_H */
