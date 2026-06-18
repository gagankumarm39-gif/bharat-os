/*
 * Bharat OS - text console subsystem.
 *
 * Sits above two low-level outputs and unifies them into one text stream:
 *   - the framebuffer (fb.c) for on-screen text, and
 *   - COM1 (serial.c), which is always mirrored so headless/automated boots
 *     capture everything the screen shows.
 *
 * The console owns a rectangular region of the framebuffer (so a decorative
 * splash can live outside it), tracks a cursor, wraps at the right edge,
 * interprets '\n', '\r', '\t' and '\b', and scrolls when it reaches the
 * bottom. It works before the framebuffer is up: in that state it simply
 * mirrors to serial and draws nothing.
 *
 * This is the layer kprintf() and panic() write through.
 */
#ifndef BHARAT_CONSOLE_H
#define BHARAT_CONSOLE_H

#include <stdint.h>
#include <stddef.h>

/* Default colours (0x00RRGGBB) used until console_set_color() is called. */
#define CONSOLE_FG_DEFAULT 0xC8C8C8   /* light grey text   */
#define CONSOLE_BG_DEFAULT 0x000000   /* black background  */

/*
 * Bind the console to the framebuffer region (x,y,w,h) in pixels and clear it.
 * Call after fb_init(). If the framebuffer is not ready the call is harmless;
 * output then goes to serial only. Safe to call again to re-bind.
 */
void console_init(uint32_t x, uint32_t y, uint32_t w, uint32_t h);

/* Clear the console region to the current background and home the cursor. */
void console_clear(void);

/* Set the active foreground / background colours for subsequent output. */
void console_set_color(uint32_t fg, uint32_t bg);

/* Write one character (interprets \n \r \t \b). Always mirrored to serial. */
void console_putc(char c);

/* Write a NUL-terminated string. */
void console_puts(const char *s);

/* Write an arbitrary buffer. */
void console_write(const char *buf, size_t len);

#endif /* BHARAT_CONSOLE_H */
