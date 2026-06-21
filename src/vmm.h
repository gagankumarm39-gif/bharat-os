/*
 * Bharat OS - Virtual Memory Manager scaffolding (Stage 3 3/6).
 *
 * Page-table manipulation over the 4-level x86_64 hierarchy that Limine already
 * set up. This milestone operates on the *currently active* address space - it
 * reads CR3, walks and edits Limine's live tables through the HHDM, and never
 * switches or replaces them. Taking ownership of CR3 is Stage 3 (4/6).
 *
 * New intermediate page tables come from the PMM (pmm_alloc_frame) and are
 * reached, like every physical frame, at phys + hhdm_offset. There is no heap,
 * no kmalloc, and no user mode here - just map/unmap/translate of kernel pages.
 */
#ifndef BHARAT_VMM_H
#define BHARAT_VMM_H

#include <stdint.h>
#include <stdbool.h>

#include "pmm.h"   /* phys_addr_t, PAGE_SIZE */

typedef uint64_t virt_addr_t;

/* Page-table entry flag bits (x86_64). */
#define PTE_PRESENT     (1ull << 0)
#define PTE_WRITABLE    (1ull << 1)
#define PTE_USER        (1ull << 2)
#define PTE_WRITETHRU   (1ull << 3)
#define PTE_NOCACHE     (1ull << 4)
#define PTE_HUGE        (1ull << 7)   /* PS: 1 GiB (PDPTE) or 2 MiB (PDE) page */
#define PTE_NX          (1ull << 63)

/* translate_page() returns this when the address is not mapped. Physical 0 is
 * a valid (if never-allocated) frame, so it cannot double as the sentinel. */
#define VMM_NO_MAPPING  (~(phys_addr_t)0)

/* Read and record the active CR3 / PML4 and the HHDM offset. No CR3 switch. */
void vmm_init(void);

/* Stage 3 (4/6): stop borrowing Limine's page tables. Build a kernel-owned
 * PML4 in a fresh PMM frame, inheriting the higher-half mappings the kernel
 * executes on (HHDM, kernel image, framebuffer) and dropping Limine's
 * lower-half identity maps. Before committing, walk the new tables and prove
 * every address the kernel is actively using (its code, its stack, the HHDM)
 * resolves identically - a miss panics safely instead of triple-faulting on
 * the switch. Then load CR3 with the new PML4, confirm the switch via a CR3
 * read-back, and repoint the map/unmap/translate APIs onto it. Panics on OOM
 * or any verification failure. Call once, after vmm_init() + vmm_selftest(). */
void vmm_adopt_kernel_pml4(void);

/* Map one 4 KiB page: virt -> phys with the given PTE flags (PTE_PRESENT is
 * added automatically). Allocates any missing intermediate tables from the
 * PMM. Returns false on OOM or if virt is already mapped (caller must unmap
 * first - no silent remap). Panics on a misaligned virt/phys. */
bool map_page(virt_addr_t virt, phys_addr_t phys, uint64_t flags);

/* Clear the leaf mapping for virt and flush its TLB entry. Intermediate tables
 * are left allocated (single permanent kernel address space). Does NOT free the
 * backing physical frame - that is the caller's. Returns false if virt was not
 * mapped at 4 KiB granularity. */
bool unmap_page(virt_addr_t virt);

/* Walk the active tables and return the physical address backing virt
 * (preserving the in-page offset), or VMM_NO_MAPPING if unmapped. Handles
 * 1 GiB / 2 MiB huge pages encountered en route. */
phys_addr_t translate_page(virt_addr_t virt);

/* Boot self-test: map a fresh PMM frame at a scratch VA, write through it,
 * confirm the write via the HHDM, translate and check, unmap, and confirm the
 * translation then fails. Serial marker per step; panics on any failure. */
void vmm_selftest(void);

/* Stage 3 (5/6): dedicated page-fault (#PF, vector 14) handler. Reads CR2 (the
 * faulting linear address) and decodes the error code (present / write / user /
 * reserved-bit / instruction-fetch), then dumps CR2, the decoded bits, CR3 and
 * RIP. A real kernel fault is unrecoverable and panics here; the boot self-test
 * (vmm_fault_test) arms a one-shot recovery path so it can prove the handler
 * end to end without bringing the system down. Called from isr_handler() for
 * vector 14; all other exceptions keep their existing fatal path. */
struct registers;
void vmm_handle_page_fault(struct registers *r);

/* Boot self-test for the #PF path: map a frame and confirm access works, unmap
 * it, then deliberately touch the now-unmapped address. Confirms #PF fires,
 * that CR2 equals the faulting address, and that the decoded error bits are
 * correct, then recovers (maps a frame so the access retries) and cleans up.
 * Recoverable by design, so it runs on every boot like the other self-tests. */
void vmm_fault_test(void);

#endif /* BHARAT_VMM_H */
