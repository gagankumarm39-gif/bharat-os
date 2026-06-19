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
 *
 * The TSS descriptor is added in Stage 2 (2/6), where it is first needed for
 * double-fault handling via an IST stack.
 */
#ifndef BHARAT_GDT_H
#define BHARAT_GDT_H

#define GDT_SEL_NULL        0x00
#define GDT_SEL_KERNEL_CODE 0x08
#define GDT_SEL_KERNEL_DATA 0x10
#define GDT_SEL_USER_CODE   0x18
#define GDT_SEL_USER_DATA   0x20

/* Build and load the kernel GDT, then reload all segment registers. */
void gdt_init(void);

#endif /* BHARAT_GDT_H */
