/*
 * Bharat OS - IRQ framework (implementation).
 *
 * See interrupts.h. Holds the per-line handler table and the single dispatch
 * routine every hardware interrupt funnels through.
 */
#include <stddef.h>

#include "interrupts.h"
#include "pic.h"

static irq_handler_t irq_handlers[IRQ_COUNT];

void irq_install_handler(uint8_t irq, irq_handler_t handler) {
    if (irq >= IRQ_COUNT)
        return;
    irq_handlers[irq] = handler;
    pic_clear_mask(irq);        /* enable the line now that it has an owner */
}

void irq_uninstall_handler(uint8_t irq) {
    if (irq >= IRQ_COUNT)
        return;
    pic_set_mask(irq);          /* mask before dropping the handler */
    irq_handlers[irq] = NULL;
}

void irq_dispatch(struct registers *r) {
    uint8_t irq = (uint8_t)(r->vector - 32);
    if (irq >= IRQ_COUNT)
        return;

    /* Spurious IRQ7/15 carry no real request and must not be EOI'd. */
    if (pic_is_spurious(irq))
        return;

    irq_handler_t handler = irq_handlers[irq];
    if (handler)
        handler(r);

    pic_send_eoi(irq);
}
