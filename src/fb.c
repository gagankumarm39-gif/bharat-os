/*
 * Bharat OS - linear framebuffer driver (low level).
 */
#include "fb.h"
#include "font8x8.h"

static volatile uint32_t *fb_mem   = 0;
static uint32_t           fb_w     = 0;
static uint32_t           fb_h     = 0;
static uint32_t           fb_pitch = 0;   /* pixels per scanline */
static bool               fb_init_done = false;

void fb_init(void *addr, uint32_t width, uint32_t height, uint32_t pitch) {
    fb_mem   = (volatile uint32_t *)addr;
    fb_w     = width;
    fb_h     = height;
    fb_pitch = pitch / 4;   /* bytes -> 32-bpp pixels */
    fb_init_done = true;
}

bool     fb_ready(void)  { return fb_init_done; }
uint32_t fb_width(void)  { return fb_w; }
uint32_t fb_height(void) { return fb_h; }

void fb_put_pixel(uint32_t x, uint32_t y, uint32_t color) {
    if (x >= fb_w || y >= fb_h) return;
    fb_mem[(uint64_t)y * fb_pitch + x] = color;
}

void fb_clear(uint32_t color) {
    fb_fill_rect(0, 0, fb_w, fb_h, color);
}

void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                  uint32_t color) {
    if (x >= fb_w || y >= fb_h) return;
    if (x + w > fb_w) w = fb_w - x;
    if (y + h > fb_h) h = fb_h - y;
    for (uint32_t yy = 0; yy < h; yy++) {
        volatile uint32_t *row = &fb_mem[(uint64_t)(y + yy) * fb_pitch + x];
        for (uint32_t xx = 0; xx < w; xx++) row[xx] = color;
    }
}

void fb_copy_rect(uint32_t dx, uint32_t dy, uint32_t sx, uint32_t sy,
                  uint32_t w, uint32_t h) {
    /* Copy top-to-bottom; correct for moving a region upwards (scroll). */
    for (uint32_t yy = 0; yy < h; yy++) {
        volatile uint32_t *d = &fb_mem[(uint64_t)(dy + yy) * fb_pitch + dx];
        volatile uint32_t *s = &fb_mem[(uint64_t)(sy + yy) * fb_pitch + sx];
        for (uint32_t xx = 0; xx < w; xx++) d[xx] = s[xx];
    }
}

void fb_draw_glyph(uint32_t px, uint32_t py, char c,
                   uint32_t fg, uint32_t bg, uint32_t scale) {
    if ((unsigned char)c >= 128) c = '?';
    const char *glyph = font8x8_basic[(unsigned char)c];
    for (uint32_t row = 0; row < FB_GLYPH_H; row++) {
        for (uint32_t col = 0; col < FB_GLYPH_W; col++) {
            uint32_t color = (glyph[row] & (1 << col)) ? fg : bg;
            for (uint32_t sy = 0; sy < scale; sy++)
                for (uint32_t sx = 0; sx < scale; sx++)
                    fb_put_pixel(px + col * scale + sx,
                                 py + row * scale + sy, color);
        }
    }
}
