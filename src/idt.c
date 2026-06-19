/*
 * Bharat OS - Interrupt Descriptor Table (implementation).
 *
 * Each gate is a 16-byte 64-bit interrupt-gate descriptor. An interrupt gate
 * (type 0xE) clears IF on entry, so handlers run with interrupts masked until
 * IRETQ. The handler address is split across three offset fields.
 */
#include <stdint.h>

#include "idt.h"
#include "gdt.h"
#include "tss.h"

struct idt_entry {
    uint16_t offset_low;    /* handler bits  0..15                    */
    uint16_t selector;      /* code segment selector                  */
    uint8_t  ist;           /* bits 0..2 = IST index, rest 0          */
    uint8_t  type_attr;     /* present | DPL | gate type              */
    uint16_t offset_mid;    /* handler bits 16..31                    */
    uint32_t offset_high;   /* handler bits 32..63                    */
    uint32_t zero;          /* reserved                               */
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

#define IDT_ENTRIES  256
#define GATE_INTERRUPT 0x8E     /* present, ring 0, 64-bit interrupt gate */

static struct idt_entry idt[IDT_ENTRIES];
static struct idt_ptr   idtr;

/* Stub entry-point tables, defined in isr_stubs.asm: 32 exception stubs
 * (vectors 0..31) and 16 IRQ stubs (vectors 32..47). */
extern uint64_t isr_stub_table[];
extern uint64_t irq_stub_table[];

static void idt_set_gate(int vec, uint64_t handler, uint8_t ist,
                         uint8_t type_attr) {
    idt[vec].offset_low  = (uint16_t)(handler & 0xFFFF);
    idt[vec].selector    = GDT_SEL_KERNEL_CODE;
    idt[vec].ist         = ist & 0x7;
    idt[vec].type_attr   = type_attr;
    idt[vec].offset_mid  = (uint16_t)((handler >> 16) & 0xFFFF);
    idt[vec].offset_high = (uint32_t)((handler >> 32) & 0xFFFFFFFF);
    idt[vec].zero        = 0;
}

void idt_init(void) {
    /* Start with everything not-present. */
    for (int i = 0; i < IDT_ENTRIES; i++)
        idt_set_gate(i, 0, 0, 0);

    /* Vectors 0..31: CPU exceptions. #DF (8) runs on IST1. */
    for (int i = 0; i < 32; i++) {
        uint8_t ist = (i == 8) ? TSS_IST_DOUBLE_FAULT : 0;
        idt_set_gate(i, isr_stub_table[i], ist, GATE_INTERRUPT);
    }

    /* Vectors 32..47: hardware IRQ lines. Handlers are registered (and lines
     * unmasked) on demand through the IRQ framework (interrupts.c). */
    for (int i = 0; i < 16; i++)
        idt_set_gate(32 + i, irq_stub_table[i], 0, GATE_INTERRUPT);

    idtr.limit = (uint16_t)(sizeof(idt) - 1);
    idtr.base  = (uint64_t)&idt;

    __asm__ volatile("lidt %0" : : "m"(idtr));
}
