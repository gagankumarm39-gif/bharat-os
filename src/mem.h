/*
 * Bharat OS - physical memory picture (Stage 3 1/6).
 *
 * A read-only snapshot of the machine's memory, gathered once at boot from the
 * Limine memory-map, HHDM, and kernel-address responses. This is purely the
 * intake step: it parses and reports the layout the bootloader handed us. The
 * physical memory manager (Stage 3 2/6) and virtual memory manager (3/6+) are
 * built on the fields recorded here - especially the HHDM offset, which is how
 * the kernel reaches any physical frame once it owns paging.
 */
#ifndef BHARAT_MEM_H
#define BHARAT_MEM_H

#include <stdint.h>

struct mem_info {
    uint64_t hhdm_offset;          /* virt = phys + hhdm_offset (direct map) */
    uint64_t kernel_phys_base;     /* physical load address of the kernel    */
    uint64_t kernel_virt_base;     /* virtual link address (higher-half)     */
    uint64_t total_ram;            /* DRAM-backed entries (excludes MMIO)     */
    uint64_t usable_ram;           /* sum of USABLE entries only              */
    uint64_t highest_usable_addr;  /* max(base+length) over USABLE entries    */
};

/* Read the Limine memmap / HHDM / kernel-address responses, fill the global
 * snapshot, and log it (total RAM, usable RAM, HHDM offset, kernel bases).
 * Panics if any required response is missing - we cannot manage memory blind. */
void mem_init(void);

/* The populated snapshot. Valid only after mem_init() has run. */
const struct mem_info *mem_get_info(void);

/* The raw Limine memory map, for consumers (the PMM) that need to walk the
 * individual regions rather than the summary. NULL before mem_init(); forward-
 * declared so this header stays independent of limine.h. */
struct limine_memmap_response;
const struct limine_memmap_response *mem_memmap(void);

#endif /* BHARAT_MEM_H */
