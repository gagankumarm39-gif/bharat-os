/*
 * Bharat OS - fatal error handler.
 */
#include "panic.h"
#include "kprintf.h"
#include "console.h"
#include "fb.h"

#include <stdarg.h>

#define PANIC_FG 0xFFFFFF   /* white text */
#define PANIC_BG 0x8B0000   /* dark red   */

void panic(const char *fmt, ...) {
    /* No interrupt handling yet, but make the intent explicit and be safe if
     * panic() is ever reached with interrupts enabled later. */
    __asm__ volatile("cli");

    /* Take over the whole screen with a red error console. If the framebuffer
     * is not up, console_init() degrades to serial-only output. */
    console_set_color(PANIC_FG, PANIC_BG);
    console_init(0, 0, fb_width(), fb_height());

    kprintf("\n");
    kprintf("*** KERNEL PANIC ***\n");

    va_list ap;
    va_start(ap, fmt);
    kvprintf(fmt, ap);
    va_end(ap);

    kprintf("\n\nSystem halted.\n");

    for (;;)
        __asm__ volatile("cli; hlt");

    __builtin_unreachable();
}
