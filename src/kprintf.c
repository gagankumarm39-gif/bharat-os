/*
 * Bharat OS - formatted kernel output (freestanding printf subset).
 */
#include "kprintf.h"
#include "console.h"

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* Length modifier parsed from the conversion spec. */
enum length { LEN_INT, LEN_LONG, LEN_LLONG, LEN_SIZE };

static int emit_str(const char *s) {
    int n = 0;
    if (!s) s = "(null)";
    for (; *s; s++) { console_putc(*s); n++; }
    return n;
}

/* Print an unsigned value in the given base with optional zero/space padding
 * to a minimum field width. Returns characters written. */
static int emit_uint(uint64_t v, unsigned base, int width,
                     bool zero_pad, bool upper) {
    char buf[64];                       /* big enough for base-2 of u64 */
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    int i = 0;

    if (v == 0) {
        buf[i++] = '0';
    } else {
        while (v) { buf[i++] = digits[v % base]; v /= base; }
    }

    int n = 0;
    for (int pad = width - i; pad > 0; pad--) {
        console_putc(zero_pad ? '0' : ' ');
        n++;
    }
    while (i > 0) { console_putc(buf[--i]); n++; }
    return n;
}

/* Signed decimal: emit the sign, then the magnitude (sign counts toward
 * width; with zero padding the sign stays left of the zeros). */
static int emit_int(int64_t v, int width, bool zero_pad) {
    if (v >= 0)
        return emit_uint((uint64_t)v, 10, width, zero_pad, false);

    uint64_t mag = (uint64_t)(-(v + 1)) + 1;   /* safe negate of INT64_MIN */
    console_putc('-');
    return 1 + emit_uint(mag, 10, width > 0 ? width - 1 : 0, zero_pad, false);
}

static uint64_t read_uint(va_list ap, enum length len) {
    switch (len) {
    case LEN_LONG:  return (uint64_t)va_arg(ap, unsigned long);
    case LEN_LLONG: return (uint64_t)va_arg(ap, unsigned long long);
    case LEN_SIZE:  return (uint64_t)va_arg(ap, size_t);
    default:        return (uint64_t)va_arg(ap, unsigned int);
    }
}

static int64_t read_int(va_list ap, enum length len) {
    switch (len) {
    case LEN_LONG:  return (int64_t)va_arg(ap, long);
    case LEN_LLONG: return (int64_t)va_arg(ap, long long);
    case LEN_SIZE:  return (int64_t)va_arg(ap, size_t);
    default:        return (int64_t)va_arg(ap, int);
    }
}

int kvprintf(const char *fmt, va_list ap) {
    int n = 0;

    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { console_putc(*p); n++; continue; }

        p++;                                    /* consume '%' */

        /* Flags: only '0' (zero pad). */
        bool zero_pad = false;
        while (*p == '0') { zero_pad = true; p++; }

        /* Minimum field width (decimal literal only). */
        int width = 0;
        while (*p >= '0' && *p <= '9') { width = width * 10 + (*p - '0'); p++; }

        /* Length modifiers. */
        enum length len = LEN_INT;
        if (*p == 'z') { len = LEN_SIZE; p++; }
        else if (*p == 'l') {
            p++;
            if (*p == 'l') { len = LEN_LLONG; p++; }
            else           { len = LEN_LONG; }
        }

        switch (*p) {
        case 'c': {
            char c = (char)va_arg(ap, int);
            console_putc(c);
            n++;
            break;
        }
        case 's':
            n += emit_str(va_arg(ap, const char *));
            break;
        case 'd':
        case 'i':
            n += emit_int(read_int(ap, len), width, zero_pad);
            break;
        case 'u':
            n += emit_uint(read_uint(ap, len), 10, width, zero_pad, false);
            break;
        case 'x':
            n += emit_uint(read_uint(ap, len), 16, width, zero_pad, false);
            break;
        case 'X':
            n += emit_uint(read_uint(ap, len), 16, width, zero_pad, true);
            break;
        case 'p': {
            uintptr_t addr = (uintptr_t)va_arg(ap, void *);
            console_putc('0'); console_putc('x'); n += 2;
            n += emit_uint((uint64_t)addr, 16,
                           width > 2 ? width - 2 : 0, true, false);
            break;
        }
        case '%':
            console_putc('%');
            n++;
            break;
        case '\0':                              /* trailing '%' */
            console_putc('%');
            n++;
            p--;                                /* let the loop terminate */
            break;
        default:                                /* unknown: print verbatim */
            console_putc('%');
            console_putc(*p);
            n += 2;
            break;
        }
    }

    return n;
}

int kprintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = kvprintf(fmt, ap);
    va_end(ap);
    return n;
}
