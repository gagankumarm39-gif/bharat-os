/*
 * Bharat OS - kernel entry point.
 *
 * Boots via the Limine protocol and brings up serial + framebuffer output.
 * (Milestone 1: behaviour-preserving refactor into serial/fb/string modules.)
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "limine.h"
#include "serial.h"
#include "fb.h"

/* ------------------------------------------------------------------------- */
/* Limine requests                                                           */
/* ------------------------------------------------------------------------- */

__attribute__((used, section(".limine_requests_start_marker")))
static volatile LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end_marker")))
static volatile LIMINE_REQUESTS_END_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile LIMINE_BASE_REVISION(3);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST,
    .revision = 0
};

/* ------------------------------------------------------------------------- */

static void hcf(void) {
    for (;;) __asm__ volatile("hlt");
}

static void draw_string(uint32_t px, uint32_t py, const char *s,
                        uint32_t fg, uint32_t scale) {
    for (; *s; s++) {
        fb_draw_glyph(px, py, *s, fg, 0x000000, scale);
        px += FB_GLYPH_W * scale;
    }
}

void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED) hcf();

    serial_init();
    serial_puts("\n");
    serial_puts("========================================\n");
    serial_puts("Hello, Bharat OS\n");
    serial_puts("========================================\n");
    serial_puts("[boot] Limine protocol handshake OK\n");

    if (framebuffer_request.response != NULL &&
        framebuffer_request.response->framebuffer_count >= 1) {

        struct limine_framebuffer *fb =
            framebuffer_request.response->framebuffers[0];

        fb_init(fb->address, fb->width, fb->height, fb->pitch);
        serial_puts("[boot] framebuffer acquired\n");

        const uint32_t saffron = 0xFF9933;
        const uint32_t white   = 0xFFFFFF;
        const uint32_t green   = 0x138808;

        fb_clear(0x000000);

        uint32_t band = fb_height() / 24;
        fb_fill_rect(0, 0, fb_width(), band, saffron);
        fb_fill_rect(0, fb_height() - band, fb_width(), band, green);

        draw_string(32, fb_height() / 2 - 16, "Hello, Bharat OS", white, 3);
        draw_string(32, fb_height() / 2 + 24,
                    "Stage 0: bootable kernel online.", saffron, 1);
    } else {
        serial_puts("[boot] WARNING: no framebuffer available\n");
    }

    serial_puts("[boot] Stage 0 complete. Halting.\n");
    hcf();
}
