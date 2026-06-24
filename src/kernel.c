/*
 * Bharat OS - kernel entry point.
 *
 * Boots via the Limine protocol, brings up serial + framebuffer, then routes
 * all text through the console subsystem.
 *
 * Stage 0: bootable "Hello, Bharat OS" (Limine, higher-half kernel).
 * Stage 1: serial / framebuffer / console subsystems + kprintf + panic.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "limine.h"
#include "serial.h"
#include "fb.h"
#include "console.h"
#include "kprintf.h"
#include "panic.h"
#include "gdt.h"
#include "tss.h"
#include "idt.h"
#include "pic.h"
#include "pit.h"
#include "interrupts.h"
#include "mem.h"
#include "pmm.h"
#include "vmm.h"
#include "heap.h"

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

/* Draw a string straight to the framebuffer (used for the boot splash, which
 * lives outside the scrolling console region). */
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

    /* Until a framebuffer console region is bound, console output is
     * serial-only - so this banner reaches the serial log exactly as before. */
    console_puts("\n");
    console_puts("========================================\n");
    console_puts("Hello, Bharat OS\n");
    console_puts("========================================\n");
    console_puts("[boot] Limine protocol handshake OK\n");

    /* Stage 2 (1/6): install the kernel's own GDT (flat segments, ring 0).
     * Replaces the GDT Limine left us with a layout we control and extend. */
    gdt_init();
    console_puts("[cpu] GDT loaded (flat segments, ring 0)\n");

    /* Stage 2 (2/6): TSS (with IST1 for #DF), then the IDT + exception gates. */
    tss_init();
    console_puts("[cpu] TSS + IST loaded (IST1 for #DF)\n");
    idt_init();
    console_puts("[cpu] IDT loaded (32 exception vectors)\n");

    /* Stage 2 (3/6): remap the 8259 PICs clear of the exception vectors and
     * mask every IRQ. Interrupts stay disabled - the PIT (4/6) is the first
     * device to unmask a line and enable them. */
    pic_remap();
    kprintf("[irq] PIC remapped to 0x20-0x2F, IMR=0x%04x (all masked)\n",
            pic_get_mask());

    if (framebuffer_request.response != NULL &&
        framebuffer_request.response->framebuffer_count >= 1) {

        struct limine_framebuffer *fb =
            framebuffer_request.response->framebuffers[0];

        fb_init(fb->address, fb->width, fb->height, fb->pitch);

        const uint32_t saffron = 0xFF9933;
        const uint32_t white   = 0xFFFFFF;
        const uint32_t green   = 0x138808;

        /* Boot splash - preserved from Stage 0 (tricolour identity + banner). */
        fb_clear(0x000000);
        uint32_t band = fb_height() / 24;
        fb_fill_rect(0, 0, fb_width(), band, saffron);
        fb_fill_rect(0, fb_height() - band, fb_width(), band, green);
        draw_string(32, fb_height() / 2 - 16, "Hello, Bharat OS", white, 3);
        draw_string(32, fb_height() / 2 + 24,
                    "Stage 1: console + kprintf + panic", saffron, 1);

        /* Scrolling console region: below the splash, above the bottom band. */
        uint32_t region_top    = fb_height() / 2 + 48;
        uint32_t region_bottom = fb_height() - band - 8;
        uint32_t region_h = region_bottom > region_top
                          ? region_bottom - region_top : 0;
        console_init(32, region_top, fb_width() - 64, region_h);

        kprintf("[boot] framebuffer acquired: %lux%lu, pitch %lu\n",
                fb->width, fb->height, fb->pitch);
        kprintf("[boot] console subsystem online\n");
    } else {
        console_puts("[boot] WARNING: no framebuffer available\n");
    }

    /* kprintf self-test: exercise the format conversions once at boot. */
    kprintf("[boot] kprintf online: dec=%d uint=%u hex=0x%08x ptr=%p\n",
            -2026, 2026u, 0xBEEFu, (void *)&framebuffer_request);
    kprintf("[boot] kprintf: str=%s char=%c pct=%% width=[%5d] size=%zu\n",
            "ok", '!', 42, sizeof(void *));

    /* Stage 2 (4/6 + 5/6): start the PIT - which registers its IRQ0 handler
     * through the interrupt framework and unmasks the line - then enable
     * interrupts. This is the first live hardware interrupt in Bharat OS. */
    pit_init(PIT_FREQUENCY);
    kprintf("[time] PIT initialised at %u Hz (IRQ0)\n", PIT_FREQUENCY);
    irq_enable();
    console_puts("[irq] interrupts enabled (sti); IRQ0 unmasked\n");

    /* Prove IRQ0 is firing: sample the tick counter, hlt until the timer has
     * advanced it by 20 (~200 ms), then sample again. B > A means the handler
     * ran. If IRQ0 never fired this would hlt forever and the marker below
     * would never print - so the test fails loudly rather than lying. */
    uint64_t ticks_a = pit_ticks();
    kprintf("[time] tick sample A: %lu\n", ticks_a);
    uint64_t start = pit_ticks();
    while (pit_ticks() - start < 20)
        __asm__ volatile("hlt");
    kprintf("[time] tick sample B: %lu (IRQ0 firing)\n", pit_ticks());

    /* Stage 3 (1/6): take in the physical memory picture from Limine - the
     * memory map, the HHDM offset, and the kernel's phys/virt base. This is
     * the ground truth the physical and virtual memory managers build on; for
     * now we only parse and report it (no allocation yet). */
    mem_init();

    /* Stage 3 (2/6): bring up the bitmap physical memory manager over that
     * map, then run its self-test (alloc several frames, prove the free count
     * falls and is restored on free). This is the first allocator in Bharat
     * OS - still physical-only; no page tables, VMM, or heap yet. */
    pmm_init();
    pmm_selftest();

    /* Stage 3 (3/6): VMM scaffolding. Read the active CR3 and expose
     * map/unmap/translate over Limine's live 4-level tables (no CR3 switch),
     * then self-test a map -> write -> translate -> unmap round-trip. */
    vmm_init();
    vmm_selftest();

    /* Stage 3 (4/6): stop borrowing Limine's page tables. Build a kernel-owned
     * PML4 (inheriting the higher-half mappings the kernel executes on), verify
     * every live address resolves in it, then switch CR3 onto it and confirm.
     * Re-run the VMM self-test afterwards to prove map/unmap/translate work on
     * the kernel's own tables, not just Limine's. */
    vmm_adopt_kernel_pml4();
    vmm_selftest();

    /* Stage 3 (5/6): dedicated page-fault handling. Exercise the #PF path end
     * to end - map a frame, access it, unmap it, then deliberately touch the
     * unmapped page so the CPU raises #PF. The handler reads CR2, decodes the
     * error code, confirms both match expectations, and heals the mapping so
     * the faulting access retries. Recoverable, so the kernel boots on. */
    vmm_fault_test();

    /* The timer must still tick after taking and handling a #PF: sample, hlt
     * until it advances, sample again. A wedged PIT would hang here forever
     * rather than print the second value. */
    uint64_t pf_ticks_a = pit_ticks();
    uint64_t pf_wait = pit_ticks();
    while (pit_ticks() - pf_wait < 10)
        __asm__ volatile("hlt");
    kprintf("[time] tick after #PF: %lu -> %lu (PIT still firing)\n",
            pf_ticks_a, pit_ticks());

    /* Stage 4 (1/6): kernel heap arena. Reserve a dedicated higher-half VA
     * window and prove it grows on demand - each page backed by a PMM frame
     * mapped through the VMM. No kmalloc/kfree yet; this is just the backing
     * store the allocator (2/6+) will carve out of. The self-test grows the
     * arena, writes across page boundaries, and confirms via translate + HHDM. */
    heap_init();
    heap_selftest();

    /* Stage 4 (2/6): first-fit free-list allocator over the arena. Prove
     * kmalloc() hands out unique, 16-aligned, writable blocks, that it grows
     * the arena automatically when no free block fits, and that earlier
     * allocations survive the expansion. */
    kmalloc_selftest();

    /* Stage 4 (3/6): kfree() + coalescing. Prove freed blocks are reused,
     * adjacent frees merge into one larger block, alloc/free stress neither
     * corrupts nor leaks, and the arena still grows on demand after frees. */
    kfree_selftest();

    /* Stage 4 (4/6): allocator diagnostics + introspection. Run a full
     * integrity walk over the arena, prove heap_stats()/largest_free_block()
     * are coherent and that the live/lifetime counters track an alloc/free
     * pair, then dump the live heap to the log. Read-only over the same
     * boundary-tagged tiling kmalloc/kfree maintain. */
    heap_diag_selftest();

#ifdef HEAP_CORRUPT_TEST
    /* Build with -DHEAP_CORRUPT_TEST to prove corruption detection: smash a
     * live block's magic and confirm heap_check() catches it. Panics either
     * way (the heap is knowingly corrupt). Not in normal boot. */
    heap_corrupt_demo();
#endif

#ifdef HEAP_DOUBLE_FREE_TEST
    /* Build with -DHEAP_DOUBLE_FREE_TEST to prove kfree()'s double-free guard:
     * the second free of the same pointer must panic. Not in normal boot. */
    heap_double_free_demo();
#endif

#ifdef EXCEPTION_TEST
    /* Build with -DEXCEPTION_TEST to prove the exception path: force a
     * divide-by-zero (#DE, vector 0). The CPU faults into isr0 -> isr_common
     * -> isr_handler(), which dumps registers and panics. Not in normal boot.
     * Done in inline asm so -O2 can't fold the division away. */
    kprintf("[test] forcing divide-by-zero (#DE)...\n");
    __asm__ volatile(
        "xorq %%rdx, %%rdx\n\t"   /* RDX:RAX = dividend                */
        "movq $1, %%rax\n\t"
        "xorq %%rcx, %%rcx\n\t"   /* divisor = 0                       */
        "divq %%rcx\n\t"          /* -> #DE                            */
        ::: "rax", "rcx", "rdx");
#endif

#ifdef PANIC_TEST
    /* Build with -DPANIC_TEST to exercise the panic path (not in normal boot). */
    panic("panic self-test: code=%d at %p reason=\"%s\"",
          42, (void *)kmain, "deliberate");
#endif

    kprintf("[boot] Stage 1 ready. Halting.\n");
    hcf();
}
