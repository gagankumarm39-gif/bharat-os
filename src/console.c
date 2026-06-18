/*
 * Bharat OS - text console subsystem.
 */
#include "console.h"
#include "fb.h"
#include "serial.h"

#define CON_SCALE 1                       /* integer font scale            */
#define CELL_W    (FB_GLYPH_W * CON_SCALE)
#define CELL_H    (FB_GLYPH_H * CON_SCALE)
#define TAB_WIDTH 4

/* Console region, in framebuffer pixels. */
static uint32_t con_x, con_y, con_w, con_h;

/* Character grid derived from the region. */
static uint32_t con_cols, con_rows;
static uint32_t cur_col, cur_row;

static uint32_t con_fg = CONSOLE_FG_DEFAULT;
static uint32_t con_bg = CONSOLE_BG_DEFAULT;

/* Drawing to the framebuffer is possible only once a region with >=1 cell
 * has been bound and the framebuffer itself is up. */
static int draw_enabled(void) {
    return fb_ready() && con_cols > 0 && con_rows > 0;
}

void console_set_color(uint32_t fg, uint32_t bg) {
    con_fg = fg;
    con_bg = bg;
}

void console_clear(void) {
    cur_col = 0;
    cur_row = 0;
    if (draw_enabled())
        fb_fill_rect(con_x, con_y, con_w, con_h, con_bg);
}

void console_init(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    con_x = x;
    con_y = y;
    con_w = w;
    con_h = h;
    con_cols = w / CELL_W;
    con_rows = h / CELL_H;
    console_clear();
}

/* Move every text line up by one, blanking the freed bottom line. */
static void console_scroll(void) {
    if (!draw_enabled()) return;

    uint32_t scrolled = (con_rows - 1) * CELL_H;
    fb_copy_rect(con_x, con_y,                 /* dest: top of region      */
                 con_x, con_y + CELL_H,        /* src:  one line down      */
                 con_cols * CELL_W, scrolled);
    /* Clear the now-duplicated bottom line. */
    fb_fill_rect(con_x, con_y + scrolled,
                 con_cols * CELL_W, CELL_H, con_bg);
}

/* Advance to the start of the next line, scrolling if at the bottom. */
static void console_newline(void) {
    cur_col = 0;
    if (cur_row + 1 < con_rows)
        cur_row++;
    else
        console_scroll();          /* stay pinned to the last row */
}

/* Draw the glyph for the current cell (no cursor movement). */
static void console_draw_cell(char c) {
    if (!draw_enabled()) return;
    fb_draw_glyph(con_x + cur_col * CELL_W,
                  con_y + cur_row * CELL_H,
                  c, con_fg, con_bg, CON_SCALE);
}

/* Put a printable glyph on screen and advance the cursor, wrapping at the
 * right edge. Serial is handled by the caller; this is screen-only. */
static void console_put_glyph(char c) {
    if (con_cols == 0) return;        /* serial-only mode */
    console_draw_cell(c);
    if (++cur_col >= con_cols)
        console_newline();
}

void console_putc(char c) {
    /* Serial is always the source of truth; mirror every byte verbatim. */
    serial_putc(c);

    switch (c) {
    case '\n':
        console_newline();
        return;
    case '\r':
        cur_col = 0;
        return;
    case '\t': {
        uint32_t target = (cur_col / TAB_WIDTH + 1) * TAB_WIDTH;
        while (cur_col < target)
            console_put_glyph(' ');
        return;
    }
    case '\b':
        if (cur_col > 0) {
            cur_col--;
            console_draw_cell(' ');
        }
        return;
    default:
        break;
    }

    /* Remaining control bytes already went to serial; nothing to draw. */
    if ((unsigned char)c < ' ') return;

    console_put_glyph(c);
}

void console_puts(const char *s) {
    for (; *s; s++) console_putc(*s);
}

void console_write(const char *buf, size_t len) {
    for (size_t i = 0; i < len; i++) console_putc(buf[i]);
}
