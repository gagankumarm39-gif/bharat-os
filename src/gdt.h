/*
 * Bharat OS - Global Descriptor Table.
 *
 * Limine hands us a working GDT, but the kernel must own its own so that later
 * stages (TSS for interrupt stacks, ring-3 user segments) have a stable, known
 * layout to extend. This Stage 2 (1/6) GDT is flat: every segment spans the
 * full address space; on x86_64 the base/limit are ignored for code/data, so
 * the descriptors exist only to set the privilege level and code/data flags.
 *
 * Selector layout (byte offsets into the table):
 *   0x00  null
 *   0x08  kernel code   (ring 0)
 *   0x10  kernel data   (ring 0)
 *   0x18  user code     (ring 3)   - reserved now, unused until user mode
 *   0x20  user data     (ring 3)   - reserved now, unused until user mode
 *   0x28  TSS           (16 bytes) - filled by tss_init(), for IST/RSP0
 */
#ifndef BHARAT_GDT_H
#define BHARAT_GDT_H

#include <stdint.h>

#define GDT_SEL_NULL        0x00
#define GDT_SEL_KERNEL_CODE 0x08
#define GDT_SEL_KERNEL_DATA 0x10
#define GDT_SEL_USER_CODE   0x18
#define GDT_SEL_USER_DATA   0x20
#define GDT_SEL_TSS         0x28

/* Build and load the kernel GDT, then reload all segment registers. */
void gdt_init(void);

/* Write the TSS system descriptor into the (already-loaded) GDT. Called by
 * tss_init() after gdt_init(); load TR separately with the GDT_SEL_TSS selector. */
void gdt_set_tss(uint64_t base, uint32_t limit);

#endif /* BHARAT_GDT_H */
