/*
 * Bharat OS - Virtual Memory Manager scaffolding (implementation).
 *
 * See vmm.h. x86_64 4-level paging splits a canonical virtual address as:
 *
 *   63:48 sign-extension | 47:39 PML4 | 38:30 PDPT | 29:21 PD | 20:12 PT | 11:0 offset
 *
 * Each table is a 4 KiB frame of 512 64-bit entries. An entry holds the
 * physical address of the next table (or the page) in bits 51:12, plus flags.
 * Every table is reached through the HHDM (phys + hhdm_offset), so we can edit
 * the live tables Limine handed us without identity mappings of our own.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "vmm.h"
#include "pmm.h"
#include "mem.h"
#include "string.h"
#include "kprintf.h"
#include "panic.h"

/* Physical-address fields and in-page offsets for each page size. */
#define ADDR_4K  0x000FFFFFFFFFF000ull
#define ADDR_2M  0x000FFFFFFFE00000ull
#define ADDR_1G  0x000FFFFFC0000000ull
#define OFF_4K   0x0000000000000FFFull
#define OFF_2M   0x00000000001FFFFFull
#define OFF_1G   0x000000003FFFFFFFull

#define PML4_IDX(v) (((v) >> 39) & 0x1FF)
#define PDPT_IDX(v) (((v) >> 30) & 0x1FF)
#define PD_IDX(v)   (((v) >> 21) & 0x1FF)
#define PT_IDX(v)   (((v) >> 12) & 0x1FF)

static uint64_t active_pml4_phys;   /* CR3 page-table base (no switch made)  */
static uint64_t hhdm;               /* phys -> virt direct-map offset         */

static inline uint64_t read_cr3(void) {
    uint64_t v;
    __asm__ volatile("mov %%cr3, %0" : "=r"(v));
    return v;
}

static inline void invlpg(virt_addr_t v) {
    __asm__ volatile("invlpg (%0)" : : "r"(v) : "memory");
}

/* A page-table frame, viewed as 512 entries, through the HHDM. */
static inline uint64_t *table_ptr(uint64_t phys) {
    return (uint64_t *)(phys + hhdm);
}

void vmm_init(void) {
    hhdm = mem_get_info()->hhdm_offset;

    uint64_t cr3 = read_cr3();
    active_pml4_phys = cr3 & ADDR_4K;

    kprintf("[vmm] active CR3        : 0x%016lx\n", cr3);
    kprintf("[vmm] active PML4 phys  : 0x%016lx\n", active_pml4_phys);
    kprintf("[vmm] HHDM offset       : 0x%016lx\n", hhdm);
    kprintf("[vmm] editing Limine's live tables (no CR3 switch this stage)\n");
}

/* Return the next-level table for table[idx], allocating and linking a fresh
 * zeroed one from the PMM if absent. Returns NULL only on PMM exhaustion. */
static uint64_t *ensure_table(uint64_t *table, uint64_t idx) {
    uint64_t e = table[idx];

    if (e & PTE_PRESENT) {
        if (e & PTE_HUGE)
            panic("vmm: huge page where a page table was expected (idx %lu)", idx);
        return table_ptr(e & ADDR_4K);
    }

    phys_addr_t frame = pmm_alloc_frame();
    if (frame == 0)
        return NULL;

    uint64_t *next = table_ptr(frame);
    memset(next, 0, PAGE_SIZE);

    /* Intermediate entries stay permissive (present + writable, supervisor);
     * the leaf PTE's flags decide the page's actual permissions. */
    table[idx] = (frame & ADDR_4K) | PTE_PRESENT | PTE_WRITABLE;
    return next;
}

bool map_page(virt_addr_t virt, phys_addr_t phys, uint64_t flags) {
    if (virt & OFF_4K)
        panic("map_page: virt 0x%016lx not page-aligned", virt);
    if (phys & OFF_4K)
        panic("map_page: phys 0x%016lx not page-aligned", phys);

    uint64_t *pml4 = table_ptr(active_pml4_phys);
    uint64_t *pdpt = ensure_table(pml4, PML4_IDX(virt));
    if (pdpt == NULL) return false;
    uint64_t *pd = ensure_table(pdpt, PDPT_IDX(virt));
    if (pd == NULL) return false;
    uint64_t *pt = ensure_table(pd, PD_IDX(virt));
    if (pt == NULL) return false;

    uint64_t *pte = &pt[PT_IDX(virt)];
    if (*pte & PTE_PRESENT)
        return false;   /* already mapped - caller must unmap first */

    /* PTE_HUGE never belongs on a 4 KiB leaf; mask it out defensively. */
    *pte = (phys & ADDR_4K) | (flags & ~PTE_HUGE) | PTE_PRESENT;
    invlpg(virt);
    return true;
}

phys_addr_t translate_page(virt_addr_t virt) {
    uint64_t *pml4 = table_ptr(active_pml4_phys);
    uint64_t e = pml4[PML4_IDX(virt)];
    if (!(e & PTE_PRESENT)) return VMM_NO_MAPPING;

    uint64_t *pdpt = table_ptr(e & ADDR_4K);
    e = pdpt[PDPT_IDX(virt)];
    if (!(e & PTE_PRESENT)) return VMM_NO_MAPPING;
    if (e & PTE_HUGE) return (e & ADDR_1G) | (virt & OFF_1G);

    uint64_t *pd = table_ptr(e & ADDR_4K);
    e = pd[PD_IDX(virt)];
    if (!(e & PTE_PRESENT)) return VMM_NO_MAPPING;
    if (e & PTE_HUGE) return (e & ADDR_2M) | (virt & OFF_2M);

    uint64_t *pt = table_ptr(e & ADDR_4K);
    e = pt[PT_IDX(virt)];
    if (!(e & PTE_PRESENT)) return VMM_NO_MAPPING;
    return (e & ADDR_4K) | (virt & OFF_4K);
}

bool unmap_page(virt_addr_t virt) {
    if (virt & OFF_4K)
        panic("unmap_page: virt 0x%016lx not page-aligned", virt);

    uint64_t *pml4 = table_ptr(active_pml4_phys);
    uint64_t e = pml4[PML4_IDX(virt)];
    if (!(e & PTE_PRESENT)) return false;

    uint64_t *pdpt = table_ptr(e & ADDR_4K);
    e = pdpt[PDPT_IDX(virt)];
    if (!(e & PTE_PRESENT) || (e & PTE_HUGE)) return false;

    uint64_t *pd = table_ptr(e & ADDR_4K);
    e = pd[PD_IDX(virt)];
    if (!(e & PTE_PRESENT) || (e & PTE_HUGE)) return false;

    uint64_t *pt = table_ptr(e & ADDR_4K);
    uint64_t *pte = &pt[PT_IDX(virt)];
    if (!(*pte & PTE_PRESENT)) return false;

    *pte = 0;                 /* leaf only; intermediate tables are retained  */
    invlpg(virt);
    return true;
}

/* ------------------------------------------------------------------------- */
/* Boot self-test                                                            */
/* ------------------------------------------------------------------------- */

void vmm_selftest(void) {
    /* A canonical higher-half address in the gap between the HHDM window and
     * the kernel image - Limine does not map here, so it is ours to scribble. */
    const virt_addr_t TEST_VA = 0xFFFFFF0000000000ull;
    const uint64_t    PATTERN = 0x0BADC0DEDEADBEEFull;

    kprintf("[vmm] self-test: begin\n");

    if (translate_page(TEST_VA) != VMM_NO_MAPPING)
        panic("[vmm] self-test: scratch VA 0x%016lx is already mapped", TEST_VA);
    kprintf("[vmm] self-test: scratch VA 0x%016lx is unmapped\n", TEST_VA);

    phys_addr_t frame = pmm_alloc_frame();
    if (frame == 0)
        panic("[vmm] self-test: PMM out of memory");
    kprintf("[vmm] self-test: allocated frame 0x%016lx\n", frame);

    if (!map_page(TEST_VA, frame, PTE_WRITABLE | PTE_NX))
        panic("[vmm] self-test: map_page failed");
    kprintf("[vmm] self-test: mapped 0x%016lx -> 0x%016lx\n", TEST_VA, frame);

    /* Write through the new virtual mapping, read it back. */
    volatile uint64_t *via_virt = (volatile uint64_t *)TEST_VA;
    *via_virt = PATTERN;
    if (*via_virt != PATTERN)
        panic("[vmm] self-test: readback through mapping mismatched");
    kprintf("[vmm] self-test: wrote 0x%016lx through the mapping\n", PATTERN);

    /* Confirm the write actually landed in the physical frame (HHDM view). */
    volatile uint64_t *via_hhdm = (volatile uint64_t *)(frame + hhdm);
    if (*via_hhdm != PATTERN)
        panic("[vmm] self-test: HHDM view of the frame does not match");
    kprintf("[vmm] self-test: HHDM view confirms the write landed\n");

    /* translate_page must recover the frame, with and without an offset. */
    phys_addr_t t = translate_page(TEST_VA);
    if (t != frame)
        panic("[vmm] self-test: translate = 0x%016lx, expected 0x%016lx", t, frame);
    phys_addr_t t_off = translate_page(TEST_VA + 0x123);
    if (t_off != frame + 0x123)
        panic("[vmm] self-test: offset translate = 0x%016lx, expected 0x%016lx",
              t_off, frame + 0x123);
    kprintf("[vmm] self-test: translate(virt) = 0x%016lx (+offset OK)\n", t);

    if (!unmap_page(TEST_VA))
        panic("[vmm] self-test: unmap_page failed");
    kprintf("[vmm] self-test: unmapped 0x%016lx\n", TEST_VA);

    if (translate_page(TEST_VA) != VMM_NO_MAPPING)
        panic("[vmm] self-test: translation still succeeds after unmap");
    kprintf("[vmm] self-test: translation fails after unmap (OK)\n");

    /* Return the data frame. The 3 intermediate tables are intentionally
     * retained (permanent kernel address space) and not freed. */
    pmm_free_frame(frame);

    kprintf("[vmm] self-test OK\n");
}
