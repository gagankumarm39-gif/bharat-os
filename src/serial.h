/*
 * Bharat OS - COM1 serial port driver (16550 UART).
 *
 * The serial port is the kernel's most reliable output: it works before the
 * framebuffer is up and is captured verbatim by QEMU for automated testing.
 */
#ifndef BHARAT_SERIAL_H
#define BHARAT_SERIAL_H

#include <stddef.h>

/* Initialise COM1 at 38400 baud, 8 data bits, no parity, one stop bit. */
void serial_init(void);

/* Write a single byte. '\n' is expanded to "\r\n". */
void serial_putc(char c);

/* Write a NUL-terminated string. */
void serial_puts(const char *s);

/* Write an arbitrary buffer. */
void serial_write(const char *buf, size_t len);

#endif /* BHARAT_SERIAL_H */
