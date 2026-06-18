/*
 * Bharat OS - formatted kernel output.
 *
 * A small freestanding printf that writes through the console subsystem (which
 * draws to the framebuffer and mirrors to serial). This is the kernel's main
 * diagnostic output call.
 *
 * Supported conversions:  %c %s %d %i %u %x %X %p %%
 * Flags / fields:         '0' zero-pad, minimum field width (decimal)
 * Length modifiers:       l, ll, z  (e.g. %lu, %llx, %zu)
 */
#ifndef BHARAT_KPRINTF_H
#define BHARAT_KPRINTF_H

#include <stdarg.h>

/* Formatted output. Returns the number of characters written. */
int kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* va_list form, so panic() and friends can forward their arguments. */
int kvprintf(const char *fmt, va_list ap);

#endif /* BHARAT_KPRINTF_H */
