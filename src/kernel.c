/*
 * Bharat OS - Stage 0 kernel entry point.
 *
 * Boots via the Limine protocol, then prints "Hello, Bharat OS" to both the
 * COM1 serial port and the Limine-provided framebuffer. Nothing else: no
 * memory management, scheduling, filesystems, networking, or GUI yet.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "limine.h"
#include "font8x8.h"

/* ------------------------------------------------------------------------- */
/* Limine requests                                                           */
/* ------------------------------------------------------------------------- */

/* Mark the start/end of the request section so the bootloader can find them. */
__attribute__((used, section(".limine_requests_start_marker")))
static volatile LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end_marker")))
static volatile LIMINE_REQUESTS_END_MARKER;

/* Tell the bootloader which base revision of the protocol we speak. */
__attribute__((used, section(".limine_requests")))
static volatile LIMINE_BASE_REVISION(3);

/* Ask Limine for a linear framebuffer. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST,
    .revision = 0
};

/* ------------------------------------------------------------------------- */
/* Freestanding C runtime helpers (GCC may emit calls to these)              */
/* ------------------------------------------------------------------------- */

void *memcpy(void *restrict dest, const void *restrict src, size_t n) {
    uint8_t *d = dest;
    const uint8_t *s = src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dest;
}

void *memset(void *dest, int c, size_t n) {
    uint8_t *d = dest;
    for (size_t i = 0; i < n; i++) d[i] = (uint8_t)c;
    return dest;
}

void *memmove(void *dest, const void *src, size_t n) {
    uint8_t *d = dest;
    const uint8_t *s = src;
    if (d < s) {
        for (size_t i = 0; i < n; i++) d[i] = s[i];
    } else if (d > s) {
        for (size_t i = n; i > 0; i--) d[i - 1] = s[i - 1];
    }
    return dest;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *pa = a, *pb = b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) return pa[i] < pb[i] ? -1 : 1;
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Port I/O                                                                  */
/* ------------------------------------------------------------------------- */

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* ------------------------------------------------------------------------- */
/* Serial (COM1, 38400 8N1)                                                  */
/* ------------------------------------------------------------------------- */

#define COM1 0x3F8

static void serial_init(void) {
    outb(COM1 + 1, 0x00);   /* disable all interrupts           */
    outb(COM1 + 3, 0x80);   /* enable DLAB (baud rate divisor)  */
    outb(COM1 + 0, 0x03);   /* divisor low  = 3 (38400 baud)    */
    outb(COM1 + 1, 0x00);   /* divisor high = 0                 */
    outb(COM1 + 3, 0x03);   /* 8 bits, no parity, one stop bit  */
    outb(COM1 + 2, 0xC7);   /* enable FIFO, clear, 14-byte irq  */
    outb(COM1 + 4, 0x0B);   /* RTS/DSR set, OUT2 on             */
}

static void serial_putc(char c) {
    if (c == '\n') serial_putc('\r');
    while ((inb(COM1 + 5) & 0x20) == 0) { }
    outb(COM1, (uint8_t)c);
}

static void serial_puts(const char *s) {
    for (; *s; s++) serial_putc(*s);
}

/* ------------------------------------------------------------------------- */
/* Framebuffer text rendering (8x8 bitmap font)                              */
/* ------------------------------------------------------------------------- */

static volatile uint32_t *fb_addr = NULL;
static uint64_t fb_width  = 0;
static uint64_t fb_height = 0;
static uint64_t fb_pitch_px = 0;   /* pixels per scanline */

static void fb_put_pixel(uint64_t x, uint64_t y, uint32_t color) {
    if (x >= fb_width || y >= fb_height) return;
    fb_addr[y * fb_pitch_px + x] = color;
}

static void fb_clear(uint32_t color) {
    for (uint64_t y = 0; y < fb_height; y++)
        for (uint64_t x = 0; x < fb_width; x++)
            fb_addr[y * fb_pitch_px + x] = color;
}

/* Draw one glyph at pixel (px, py) using an integer scale factor. */
static void fb_draw_char(uint64_t px, uint64_t py, char c, uint32_t color,
                         uint64_t scale) {
    if ((unsigned char)c >= 128) c = '?';
    const char *glyph = font8x8_basic[(unsigned char)c];
    for (uint64_t row = 0; row < 8; row++) {
        for (uint64_t col = 0; col < 8; col++) {
            if (glyph[row] & (1 << col)) {
                for (uint64_t sy = 0; sy < scale; sy++)
                    for (uint64_t sx = 0; sx < scale; sx++)
                        fb_put_pixel(px + col * scale + sx,
                                     py + row * scale + sy, color);
            }
        }
    }
}

static void fb_draw_string(uint64_t px, uint64_t py, const char *s,
                           uint32_t color, uint64_t scale) {
    for (; *s; s++) {
        fb_draw_char(px, py, *s, color, scale);
        px += 8 * scale;
    }
}

/* ------------------------------------------------------------------------- */
/* Entry point                                                               */
/* ------------------------------------------------------------------------- */

static void hcf(void) {
    for (;;) __asm__ volatile("hlt");
}

void kmain(void) {
    /* Refuse to run if the bootloader does not support our base revision. */
    if (!LIMINE_BASE_REVISION_SUPPORTED) hcf();

    serial_init();
    serial_puts("\n");
    serial_puts("========================================\n");
    serial_puts("Hello, Bharat OS\n");
    serial_puts("========================================\n");
    serial_puts("[boot] Limine protocol handshake OK\n");

    /* Framebuffer. */
    if (framebuffer_request.response != NULL &&
        framebuffer_request.response->framebuffer_count >= 1) {

        struct limine_framebuffer *fb =
            framebuffer_request.response->framebuffers[0];

        fb_addr     = (volatile uint32_t *)fb->address;
        fb_width    = fb->width;
        fb_height   = fb->height;
        fb_pitch_px = fb->pitch / 4;

        serial_puts("[boot] framebuffer acquired\n");

        const uint32_t saffron = 0xFF9933;
        const uint32_t white   = 0xFFFFFF;
        const uint32_t green   = 0x138808;

        fb_clear(0x000000);

        /* Tricolour bars reminiscent of the Indian flag. */
        uint64_t band = fb_height / 24;
        for (uint64_t y = 0; y < band; y++)
            for (uint64_t x = 0; x < fb_width; x++)
                fb_addr[y * fb_pitch_px + x] = saffron;
        for (uint64_t y = fb_height - band; y < fb_height; y++)
            for (uint64_t x = 0; x < fb_width; x++)
                fb_addr[y * fb_pitch_px + x] = green;

        fb_draw_string(32, fb_height / 2 - 16, "Hello, Bharat OS",
                       white, 3);
        fb_draw_string(32, fb_height / 2 + 24,
                       "Stage 0: bootable kernel online.", saffron, 1);
    } else {
        serial_puts("[boot] WARNING: no framebuffer available\n");
    }

    serial_puts("[boot] Stage 0 complete. Halting.\n");
    hcf();
}
