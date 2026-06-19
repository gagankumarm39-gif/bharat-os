/*
 * Bharat OS - 8259A Programmable Interrupt Controller.
 *
 * The legacy PC has two cascaded 8259 PICs. At power-on they raise hardware
 * IRQs on vectors 0x08-0x0F (master) and 0x70-0x77 (slave) - and 0x08-0x0F
 * collide with CPU exceptions (#DF, #TS, #GP, ...). We remap them to the
 * contiguous range 0x20-0x2F (vectors 32..47), clear of the 0..31 exception
 * block, and mask every line until a handler is installed.
 *
 * This milestone (Stage 2 3/6) brings up the controller and its mask/EOI/
 * spurious-detection helpers. No IRQ is unmasked and interrupts are NOT enabled
 * here - the PIT (4/6) is the first device to actually use these.
 */
#ifndef BHARAT_PIC_H
#define BHARAT_PIC_H

#include <stdint.h>
#include <stdbool.h>

/* Remapped vector bases: IRQ0..7 -> 0x20..0x27, IRQ8..15 -> 0x28..0x2F. */
#define PIC1_VECTOR_OFFSET 0x20
#define PIC2_VECTOR_OFFSET 0x28

/* Remap both PICs to 0x20-0x2F and mask all 16 IRQ lines. */
void pic_remap(void);

/* Mask (disable) / unmask (enable) a single IRQ line, 0..15. */
void pic_set_mask(uint8_t irq);
void pic_clear_mask(uint8_t irq);

/* Signal End-Of-Interrupt for a serviced IRQ (master and, if irq>=8, slave). */
void pic_send_eoi(uint8_t irq);

/* Combined 16-bit Interrupt Mask / In-Service / Interrupt-Request registers
 * (slave in the high byte). IMR is read straight from the data ports; ISR/IRR
 * are read via OCW3. */
uint16_t pic_get_mask(void);
uint16_t pic_get_isr(void);
uint16_t pic_get_irr(void);

/* True if IRQ7 or IRQ15 fired without its in-service bit set - i.e. a spurious
 * interrupt that must NOT be EOI'd (IRQ7), or EOI'd on the master only (IRQ15).
 * Returns false for every other line. */
bool pic_is_spurious(uint8_t irq);

#endif /* BHARAT_PIC_H */
