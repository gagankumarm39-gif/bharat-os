/*
 * Bharat OS - fatal error handler.
 *
 * panic() is called when the kernel hits an unrecoverable condition. It paints
 * an unmistakable full-screen red error console, prints a formatted message to
 * both framebuffer and serial, disables interrupts, and halts the CPU forever.
 * It never returns.
 */
#ifndef BHARAT_PANIC_H
#define BHARAT_PANIC_H

__attribute__((noreturn, format(printf, 1, 2)))
void panic(const char *fmt, ...);

#endif /* BHARAT_PANIC_H */
