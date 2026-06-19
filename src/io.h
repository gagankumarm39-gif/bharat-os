/*
 * Bharat OS - x86 port I/O helpers.
 *
 * Thin wrappers around the IN/OUT instructions. Shared by every driver that
 * talks to a legacy port-mapped device (UART, PIC, PIT, ...). io_wait() burns a
 * tiny amount of time by writing to an unused port (0x80) - the 8259 PIC needs
 * a short settle between command writes on older hardware and emulators.
 */
#ifndef BHARAT_IO_H
#define BHARAT_IO_H

#include <stdint.h>

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* Short delay by writing to the conventional unused "POST" port 0x80. */
static inline void io_wait(void) {
    __asm__ volatile("outb %%al, $0x80" : : "a"((uint8_t)0));
}

#endif /* BHARAT_IO_H */
