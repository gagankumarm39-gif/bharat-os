/*
 * Bharat OS - linear framebuffer driver (low level).
 *
 * Knows nothing about the bootloader: kmain extracts the framebuffer details
 * from Limine and hands them here. Assumes a 32-bpp packed RGB framebuffer
 * (what Limine provides on x86_64). All colours are 0x00RRGGBB.
 *
 * This layer draws pixels, rectangles and single glyphs. Higher-level text
 * flow (cursor, scrolling) lives in the console subsystem.
 */
#ifndef BHARAT_FB_H
#define BHARAT_FB_H

#include <stdint.h>
#include <stdbool.h>

#define FB_GLYPH_W 8
#define FB_GLYPH_H 8

/* Initialise from a 32-bpp framebuffer. pitch is in bytes. */
void fb_init(void *addr, uint32_t width, uint32_t height, uint32_t pitch);

bool     fb_ready(void);
uint32_t fb_width(void);
uint32_t fb_height(void);

void fb_put_pixel(uint32_t x, uint32_t y, uint32_t color);
void fb_clear(uint32_t color);
void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color);

/* Copy a w*h pixel block from (sx,sy) to (dx,dy). Safe for upward moves. */
void fb_copy_rect(uint32_t dx, uint32_t dy, uint32_t sx, uint32_t sy,
                  uint32_t w, uint32_t h);

/*
 * Draw one ASCII glyph at pixel (px,py), scaled by an integer factor. The
 * glyph cell is filled with bg first so it cleanly overwrites old content.
 */
void fb_draw_glyph(uint32_t px, uint32_t py, char c,
                   uint32_t fg, uint32_t bg, uint32_t scale);

#endif /* BHARAT_FB_H */
