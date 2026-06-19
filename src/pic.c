/*
 * Bharat OS - 8259A PIC driver (implementation).
 *
 * See pic.h. Initialisation follows the classic ICW1..ICW4 sequence, with an
 * io_wait() between command writes for older hardware / emulators that need the
 * controller to settle.
 */
#include <stdint.h>
#include <stdbool.h>

#include "pic.h"
#include "io.h"

/* Command (A0=0) and data (A0=1) ports for each controller. */
#define PIC1_CMD   0x20
#define PIC1_DATA  0x21
#define PIC2_CMD   0xA0
#define PIC2_DATA  0xA1

#define PIC_EOI    0x20         /* OCW2: non-specific End-Of-Interrupt    */

#define ICW1_INIT  0x11         /* begin init, expect ICW4                */
#define ICW4_8086  0x01         /* 8086/88 mode                           */

#define ICW3_MASTER_SLAVE 0x04  /* slave is wired to master IRQ2 (bit 2)  */
#define ICW3_SLAVE_ID     0x02  /* slave cascade identity = 2             */

#define OCW3_READ_IRR 0x0A
#define OCW3_READ_ISR 0x0B

void pic_remap(void) {
    /* ICW1: start initialisation in cascade mode. */
    outb(PIC1_CMD, ICW1_INIT); io_wait();
    outb(PIC2_CMD, ICW1_INIT); io_wait();

    /* ICW2: vector offset for each controller. */
    outb(PIC1_DATA, PIC1_VECTOR_OFFSET); io_wait();
    outb(PIC2_DATA, PIC2_VECTOR_OFFSET); io_wait();

    /* ICW3: describe the master/slave cascade wiring. */
    outb(PIC1_DATA, ICW3_MASTER_SLAVE); io_wait();
    outb(PIC2_DATA, ICW3_SLAVE_ID);     io_wait();

    /* ICW4: 8086 mode. */
    outb(PIC1_DATA, ICW4_8086); io_wait();
    outb(PIC2_DATA, ICW4_8086); io_wait();

    /* Mask every line; handlers unmask their own IRQ when installed. */
    outb(PIC1_DATA, 0xFF);
    outb(PIC2_DATA, 0xFF);
}

void pic_set_mask(uint8_t irq) {
    uint16_t port = (irq < 8) ? PIC1_DATA : PIC2_DATA;
    uint8_t  bit  = (irq < 8) ? irq : (uint8_t)(irq - 8);
    outb(port, (uint8_t)(inb(port) | (1u << bit)));
}

void pic_clear_mask(uint8_t irq) {
    uint16_t port = (irq < 8) ? PIC1_DATA : PIC2_DATA;
    uint8_t  bit  = (irq < 8) ? irq : (uint8_t)(irq - 8);
    outb(port, (uint8_t)(inb(port) & ~(1u << bit)));
}

void pic_send_eoi(uint8_t irq) {
    /* A slave IRQ must be acknowledged on the slave first, then the master
     * (which sees it as the cascade IRQ2). */
    if (irq >= 8)
        outb(PIC2_CMD, PIC_EOI);
    outb(PIC1_CMD, PIC_EOI);
}

/* Read a 16-bit OCW3 register (ISR or IRR) across both controllers. */
static uint16_t pic_get_reg(uint8_t ocw3) {
    outb(PIC1_CMD, ocw3);
    outb(PIC2_CMD, ocw3);
    return (uint16_t)(((uint16_t)inb(PIC2_CMD) << 8) | inb(PIC1_CMD));
}

uint16_t pic_get_isr(void) { return pic_get_reg(OCW3_READ_ISR); }
uint16_t pic_get_irr(void) { return pic_get_reg(OCW3_READ_IRR); }

uint16_t pic_get_mask(void) {
    return (uint16_t)(((uint16_t)inb(PIC2_DATA) << 8) | inb(PIC1_DATA));
}

bool pic_is_spurious(uint8_t irq) {
    /* A spurious interrupt is signalled without its in-service bit set. Only
     * the lowest-priority line of each controller (IRQ7, IRQ15) can be
     * spurious. */
    if (irq == 7)
        return (pic_get_isr() & (1u << 7)) == 0;
    if (irq == 15)
        return (pic_get_isr() & (1u << 15)) == 0;
    return false;
}
