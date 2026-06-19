/*
 * Bharat OS - hardware interrupt (IRQ) framework.
 *
 * A thin layer over the PIC and the IDT that lets device drivers register a C
 * handler for an IRQ line without touching the controller directly. The flow:
 *
 *   irq0..irq15 stubs (isr_stubs.asm) -> isr_handler() -> irq_dispatch()
 *       -> registered handler -> EOI
 *
 * Registering a handler unmasks its line; uninstalling masks it again. Spurious
 * IRQ7/15 are filtered here so handlers never see them. CPU exceptions (vectors
 * 0..31) do NOT go through this path - they remain fatal in isr.c.
 */
#ifndef BHARAT_INTERRUPTS_H
#define BHARAT_INTERRUPTS_H

#include <stdint.h>

#include "isr.h"        /* struct registers */

/* Number of IRQ lines on the cascaded 8259 pair. */
#define IRQ_COUNT 16

/* A device IRQ handler. Receives the saved register frame (often unused). */
typedef void (*irq_handler_t)(struct registers *r);

/* Register/replace the handler for an IRQ line and unmask it. */
void irq_install_handler(uint8_t irq, irq_handler_t handler);

/* Mask an IRQ line and drop its handler. */
void irq_uninstall_handler(uint8_t irq);

/* Common dispatch for IRQ vectors (32..47); called from isr_handler(). */
void irq_dispatch(struct registers *r);

/* Enable / disable maskable interrupts on this CPU. */
static inline void irq_enable(void)  { __asm__ volatile("sti"); }
static inline void irq_disable(void) { __asm__ volatile("cli"); }

#endif /* BHARAT_INTERRUPTS_H */
