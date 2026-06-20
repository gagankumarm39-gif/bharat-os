/*
 * Bharat OS - physical memory picture (implementation).
 *
 * See mem.h. Stage 3 (1/6): memory-map intake only. We declare the three
 * Limine requests the memory managers need, validate their responses, walk the
 * map once to total things up, and print the result. No allocation happens
 * here - this milestone just establishes (and proves we can read) the ground
 * truth everything else will stand on.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "limine.h"
#include "mem.h"
#include "kprintf.h"
#include "panic.h"

/* ------------------------------------------------------------------------- */
/* Limine requests                                                           */
/*                                                                           */
/* Placed in the .limine_requests section exactly like framebuffer_request   */
/* (kernel.c); the linker groups the whole section between the start/end      */
/* markers, so it does not matter which translation unit they live in. The    */
/* bootloader fills in .response before kmain runs.                           */
/* ------------------------------------------------------------------------- */

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_kernel_address_request kernel_address_request = {
    .id = LIMINE_KERNEL_ADDRESS_REQUEST,
    .revision = 0
};

/* ------------------------------------------------------------------------- */

/* Zero-initialised in .bss; populated by mem_init(). */
static struct mem_info info;

/* True for entry types that back real DRAM, so "total RAM" reflects physical
 * memory present rather than MMIO/PCI windows. RESERVED, BAD_MEMORY, and the
 * FRAMEBUFFER aperture are address space, not RAM, and are excluded - otherwise
 * a multi-GiB high PCI hole inflates the total far past the installed memory. */
static bool entry_is_ram(uint64_t type) {
    switch (type) {
    case LIMINE_MEMMAP_USABLE:
    case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
    case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
    case LIMINE_MEMMAP_ACPI_NVS:
    case LIMINE_MEMMAP_KERNEL_AND_MODULES:
        return true;
    default:
        return false;
    }
}

static const char *memmap_type_name(uint64_t type) {
    switch (type) {
    case LIMINE_MEMMAP_USABLE:                 return "usable";
    case LIMINE_MEMMAP_RESERVED:               return "reserved";
    case LIMINE_MEMMAP_ACPI_RECLAIMABLE:       return "ACPI reclaimable";
    case LIMINE_MEMMAP_ACPI_NVS:               return "ACPI NVS";
    case LIMINE_MEMMAP_BAD_MEMORY:             return "bad memory";
    case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE: return "bootloader reclaimable";
    case LIMINE_MEMMAP_KERNEL_AND_MODULES:     return "kernel and modules";
    case LIMINE_MEMMAP_FRAMEBUFFER:            return "framebuffer";
    default:                                   return "unknown";
    }
}

void mem_init(void) {
    /* Without these three responses we cannot manage memory at all - fail
     * loudly rather than guess. (panic() degrades to serial if needed.) */
    if (memmap_request.response == NULL)
        panic("mem_init: Limine memory-map response missing");
    if (hhdm_request.response == NULL)
        panic("mem_init: Limine HHDM response missing");
    if (kernel_address_request.response == NULL)
        panic("mem_init: Limine kernel-address response missing");

    info.hhdm_offset      = hhdm_request.response->offset;
    info.kernel_phys_base = kernel_address_request.response->physical_base;
    info.kernel_virt_base = kernel_address_request.response->virtual_base;

    struct limine_memmap_response *mm = memmap_request.response;

    kprintf("[mm] memory map: %lu entries\n", mm->entry_count);

    for (uint64_t i = 0; i < mm->entry_count; i++) {
        struct limine_memmap_entry *e = mm->entries[i];

        if (entry_is_ram(e->type))
            info.total_ram += e->length;
        if (e->type == LIMINE_MEMMAP_USABLE) {
            info.usable_ram += e->length;
            uint64_t top = e->base + e->length;
            if (top > info.highest_usable_addr)
                info.highest_usable_addr = top;
        }

        kprintf("[mm]   [0x%016lx-0x%016lx] %8lu KiB  %s\n",
                e->base, e->base + e->length,
                e->length / 1024, memmap_type_name(e->type));
    }

    kprintf("[mm] total RAM           : %lu MiB (%lu bytes)\n",
            info.total_ram / (1024 * 1024), info.total_ram);
    kprintf("[mm] usable RAM          : %lu MiB (%lu bytes)\n",
            info.usable_ram / (1024 * 1024), info.usable_ram);
    kprintf("[mm] highest usable addr : 0x%016lx\n", info.highest_usable_addr);
    kprintf("[mm] HHDM offset         : 0x%016lx\n", info.hhdm_offset);
    kprintf("[mm] kernel phys base    : 0x%016lx\n", info.kernel_phys_base);
    kprintf("[mm] kernel virt base    : 0x%016lx\n", info.kernel_virt_base);
}

const struct mem_info *mem_get_info(void) {
    return &info;
}

const struct limine_memmap_response *mem_memmap(void) {
    return memmap_request.response;
}
