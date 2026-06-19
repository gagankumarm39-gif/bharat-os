/*
 * Bharat OS - PIT driver (implementation).
 *
 * See pit.h. The PIT runs from a fixed 1.193182 MHz oscillator; dividing that
 * by a 16-bit reload value sets the output frequency. Channel 0's output is the
 * IRQ0 line.
 */
#include <stdint.h>

#include "pit.h"
#include "io.h"
#include "interrupts.h"

#define PIT_CH0_DATA 0x40       /* channel 0 data port                     */
#define PIT_COMMAND  0x43       /* mode/command register                   */
#define PIT_BASE_HZ  1193182u   /* input oscillator frequency              */

/* Command byte: channel 0, access lo+hi byte, mode 3 (square wave), binary. */
#define PIT_INIT_CMD 0x36

static volatile uint64_t tick_count = 0;

/* IRQ0 handler, invoked by the interrupt framework on every PIT tick. */
static void pit_irq(struct registers *r) {
    (void)r;
    tick_count++;
}

void pit_init(uint32_t hz) {
    uint32_t divisor = PIT_BASE_HZ / hz;

    /* Clamp to the 16-bit reload register's range. */
    if (divisor > 0xFFFF) divisor = 0xFFFF;
    if (divisor < 1)      divisor = 1;

    outb(PIT_COMMAND, PIT_INIT_CMD);
    outb(PIT_CH0_DATA, (uint8_t)(divisor & 0xFF));         /* low byte  */
    outb(PIT_CH0_DATA, (uint8_t)((divisor >> 8) & 0xFF));  /* high byte */

    /* Register with the IRQ framework, which also unmasks IRQ0. */
    irq_install_handler(0, pit_irq);
}

uint64_t pit_ticks(void) {
    return tick_count;
}
