/*
 * Bharat OS - COM1 serial port driver (16550 UART).
 */
#include <stdint.h>

#include "serial.h"

#define COM1 0x3F8

#define UART_DATA        (COM1 + 0)   /* data / divisor low (DLAB=1) */
#define UART_IER         (COM1 + 1)   /* interrupt enable / div high */
#define UART_FCR         (COM1 + 2)   /* FIFO control                */
#define UART_LCR         (COM1 + 3)   /* line control                */
#define UART_MCR         (COM1 + 4)   /* modem control               */
#define UART_LSR         (COM1 + 5)   /* line status                 */

#define LSR_THR_EMPTY    0x20         /* transmitter holding empty   */

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

void serial_init(void) {
    outb(UART_IER, 0x00);   /* disable all interrupts          */
    outb(UART_LCR, 0x80);   /* enable DLAB (baud rate divisor) */
    outb(UART_DATA, 0x03);  /* divisor low  = 3 (38400 baud)   */
    outb(UART_IER, 0x00);   /* divisor high = 0                */
    outb(UART_LCR, 0x03);   /* 8 bits, no parity, one stop bit */
    outb(UART_FCR, 0xC7);   /* enable FIFO, clear, 14-byte irq */
    outb(UART_MCR, 0x0B);   /* RTS/DSR set, OUT2 on            */
}

void serial_putc(char c) {
    if (c == '\n') serial_putc('\r');
    while ((inb(UART_LSR) & LSR_THR_EMPTY) == 0) { }
    outb(UART_DATA, (uint8_t)c);
}

void serial_puts(const char *s) {
    for (; *s; s++) serial_putc(*s);
}

void serial_write(const char *buf, size_t len) {
    for (size_t i = 0; i < len; i++) serial_putc(buf[i]);
}
