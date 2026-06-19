/*
 * Bharat OS - interrupt service routine frame + C dispatch.
 *
 * Every exception (and later, every IRQ) enters through an assembly stub in
 * isr_stubs.asm that builds an identical stack frame and calls isr_handler with
 * a pointer to it. The struct below mirrors that frame exactly - the field
 * order is the reverse of the push order in isr_common, so changing one without
 * the other will silently corrupt the dump.
 */
#ifndef BHARAT_ISR_H
#define BHARAT_ISR_H

#include <stdint.h>

struct registers {
    /* Pushed by isr_common, in reverse (r15 is at the lowest address). */
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;

    /* Pushed by the per-vector stub: vector number, then error code
     * (a real CPU error code, or 0 for vectors that don't supply one). */
    uint64_t vector;
    uint64_t error_code;

    /* Pushed by the CPU on interrupt entry. */
    uint64_t rip, cs, rflags, rsp, ss;
} __attribute__((packed));

/* Called from isr_common (isr_stubs.asm). */
void isr_handler(struct registers *r);

#endif /* BHARAT_ISR_H */
