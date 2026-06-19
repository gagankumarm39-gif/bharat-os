/*
 * Bharat OS - Interrupt Descriptor Table.
 *
 * Installs a 256-entry IDT and wires vectors 0..31 to the exception stubs in
 * isr_stubs.asm. The double-fault gate (#8) runs on IST1 (see tss.c). Remaining
 * vectors are present-bit clear until later milestones add IRQ handlers.
 *
 * Requires gdt_init() + tss_init() first (the gates reference the kernel code
 * selector and the #DF gate references the TSS's IST1).
 */
#ifndef BHARAT_IDT_H
#define BHARAT_IDT_H

void idt_init(void);

#endif /* BHARAT_IDT_H */
