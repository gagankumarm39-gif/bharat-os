# Bharat OS — Engineering Journal

Reverse-chronological log of decisions, problems, and how they were solved.

---

## 2026-06-18 — Phase 0 + Stage 0

### Phase 0: environment setup (complete)

Brought up the toolchain on WSL2 (Ubuntu 24.04) and verified each tool:

- **GCC 13.3.0** — kernel C compiler (used freestanding, no libc).
- **NASM 2.16.01** — assembler (reserved for later assembly stubs).
- **GNU ld 2.42** — linker, driven by a custom higher-half script.
- **Git 2.43.0** — version control.
- **QEMU 8.2.2** — `qemu-system-x86_64` emulator for boot testing.
- **xorriso 1.5.6** / **mtools 4.0.43** — ISO authoring.

All confirmed working. Phase 0 closed.

### Stage 0: bootable "Hello, Bharat OS"

**Bootloader choice — Limine.** Picked Limine over GRUB/multiboot: it boots a
clean 64-bit higher-half kernel directly (no 32-bit trampoline), hands us a
ready framebuffer, and supports both BIOS and UEFI from a single ISO.

- Cloned the `v9.x-binary` branch. The latest `v11.x-binary` no longer ships
  `limine.h` in the binary branch, and `v9.x-binary` is the most recent branch
  that bundles both the boot files and a matching protocol header — so we
  pinned to v9.x for a consistent API.
- Using **base revision 3** of the Limine protocol, with the requests placed in
  a dedicated `.limine_requests` section bracketed by start/end markers.

**Higher-half layout.** Kernel is linked at `0xffffffff80000000` (top 2 GiB),
which is what `-mcmodel=kernel` requires. Compiled freestanding with SSE/MMX/
x87 and the red zone disabled (no FPU state or red zone before we set them up).

**Output.** `kmain()` does two independent things:
1. Initializes COM1 (38400 8N1) and writes the banner to serial.
2. Reads the Limine framebuffer response and renders text with an embedded
   public-domain 8x8 bitmap font (`font8x8_basic`, by Daniel Hepper / IBM VGA,
   Public Domain). Added saffron/green tricolour bars as a nod to the name.

**Font integration.** Each glyph is 8 bytes (one per row), bit 0 = leftmost
pixel. Rendered with an integer scale factor so the banner is legible at common
resolutions.

**Build & ISO.** `make` compiles the kernel, then `scripts/make_iso.sh` lays out
an `iso_root` tree (kernel + `limine.conf` + Limine BIOS/UEFI artefacts),
builds a hybrid El-Torito ISO with `xorriso`, and runs `limine bios-install`.

**Verification.** `scripts/verify.sh` boots headless, captures the serial log to
a file, and grabs a framebuffer screenshot over QMP — then asserts the serial
banner is present and the framebuffer is non-blank.

#### Issues hit & fixes
- *`limine.h` missing in v11.x-binary* → pinned to `v9.x-binary`, which still
  bundles the header.
- *Heredoc quoting* while writing `kernel.c` through nested shells mangled the
  many `'\n'`/`'?'` char literals → switched to writing files on the Windows
  side and copying them into WSL via `/mnt/c`.

**Result:** ✅ Verified 2026-06-18. Serial printed the banner; framebuffer rendered `Hello, Bharat OS` (1280x800) with the tricolour bands. `make && scripts/verify.sh` passes both checks.

### Next
Stage 1 (core kernel I/O: console + kprintf + panic).

---

## 2026-06-18 — Stage 1: core kernel I/O

Built the reusable output stack on top of Stage 0. Resumed from the
modularization commit (`4789e6b`, "Stage 1 (1/4)"), which had already split the
Stage 0 kernel into `serial`, `fb` and `string` modules.

**Numbering correction.** An earlier `PROGRESS.md` draft labelled "Stage 1" as
GDT/IDT/interrupts. That contradicts the architecture doc and the commit history
("Stage 1 (1/4): modularize…"). Stage 1 is the core-I/O milestone; GDT/IDT is now
Stage 2. `PROGRESS.md` renumbered accordingly.

**Console subsystem (`console.c/.h`).** A text layer over the framebuffer and
serial. It owns a rectangular framebuffer region (so the boot splash can live
outside it), tracks a cursor, wraps at the right edge, interprets `\n \r \t \b`,
and scrolls with `fb_copy_rect` when it reaches the bottom. Every byte is
mirrored to COM1, so headless/automated boots capture exactly what's on screen.
It works before the framebuffer is up (serial-only) — which is why the Stage 0
serial banner still appears byte-for-byte: those lines are printed before the
console region is bound.

**kprintf (`kprintf.c/.h`).** A freestanding printf subset writing through the
console: `%c %s %d %i %u %x %X %p %%`, minimum field width, `0` zero-padding, and
`l`/`ll`/`z` length modifiers. `kvprintf` is exposed so `panic()` can forward its
varargs. Used `__attribute__((format(printf,…)))` — which immediately caught a
real bug: Limine's framebuffer dimensions are `uint64_t`, so the boot log needed
`%lu`, not `%u`.

**panic (`panic.c/.h`).** `noreturn` fatal handler: `cli`, repaint the whole
screen as a red error console, dump a formatted message to framebuffer + serial,
then `hlt` forever. Verified with a `-DPANIC_TEST` build (kept out of the normal
boot path) — the panic banner and message print and the kernel halts before
"Stage 1 ready".

**Result:** ✅ Verified 2026-06-18. `make` is warning-clean; `scripts/verify.sh`
passes (serial banner + non-blank framebuffer). Output path is
`kprintf → console → {framebuffer, serial}`. Stage 0 splash preserved.

### Next
Stage 2 (GDT / IDT / interrupts) — deliberately NOT started until Stage 1 is
signed off.

---

## 2026-06-19 — Stage 2: CPU control & interrupts

Took ownership of the CPU's protection and interrupt machinery from Limine, in
six verified milestones. Each was built, run through `scripts/verify.sh`, and
committed separately; an `-DEXCEPTION_TEST` fault-injection build proved the
trap path at every step after the IDT existed.

Milestones / commits:

- **1/6 `9bbbef3`** — `io.h`, GDT, NASM build integration.
- **2/6 `62835f5`** — TSS + IST, IDT, exception stubs + dispatch, fault inject.
- **3/6 `11faaf1`** — 8259 PIC remap, masking, EOI, spurious detection.
- **4/6 `060df1e`** — PIT @100 Hz, IRQ0 handler, tick counter, `sti`.
- **5/6 `0bb6df4`** — interrupt framework + IRQ registration; PIT refactor.
- **6/6** — this documentation update.

### Architecture decisions

**Build: NASM integration.** Stage 2 needs hand-written assembly (segment/CS
reload, ISR stubs). Added a `nasm -f elf64` rule to the Makefile and folded
`src/*.asm` objects into the link. Each `.asm` ends with a
`.note.GNU-stack` (`noexec`) section so the linker stops warning about an
executable stack — keeps `make` warning-clean, which is a project invariant.

**GDT (`gdt.[ch]` + `gdt_flush.asm`).** Limine hands us a working GDT, but the
kernel must own one it can extend. Built a flat layout — null, kernel code
`0x08`, kernel data `0x10`, plus reserved user code `0x18` / data `0x20` slots
so the selector numbers never move once user mode arrives. On x86_64 the
base/limit are ignored for code/data, so the descriptors exist only to set
privilege and the long-mode (`L`) code flag. `CS` can't be loaded with `mov`, so
`gdt_flush` reloads it via a far return: pop the return address, push
`0x08`/RIP, `retfq`. A bad GDT triple-faults before the next line prints, so the
boot is the test.

**TSS + IST (`tss.[ch]`).** Long mode keeps the TSS only for stack pointers:
`RSP0` (ring transitions, unused until user mode) and the Interrupt Stack Table.
We route **#DF (double fault) onto IST1** — its own 16 KiB stack — so a corrupt
or overflowed kernel stack can still report instead of triple-faulting while
pushing the fault frame. The 16-byte TSS system descriptor lives in GDT slots
5–6 (selector `0x28`); `gdt_set_tss()` writes it into the already-loaded GDT and
`tss_init()` does `ltr`. Decision (per Stage 2 plan adjustment): TSS landed in
2/6 alongside the IDT, where IST is first actually needed, not in 1/6.

**IDT + exception handling (`idt.[ch]`, `isr.[ch]`, `isr_stubs.asm`).** 256-entry
table of 64-bit interrupt gates (type `0x8E`, which clears IF on entry).
Per-vector asm stubs normalise the frame: vectors that don't carry a CPU error
code push a dummy `0`, then every stub pushes its vector number and jumps to a
common tail that saves all GP registers and calls `isr_handler(struct
registers *)`. `struct registers` mirrors the push order exactly. For now every
CPU exception is fatal — full register dump to serial + screen, then `panic()`.
Proven with a divide-by-zero (`#DE`) forced in inline asm (so `-O2` can't fold
it away): vector 0, `CS=0x08`/`SS=0x10` confirming our selectors, then panic.

**PIC remap (`pic.[ch]`).** The two cascaded 8259s power up raising IRQs on
vectors `0x08–0x0F`, which collide with the exception block. Remapped them to a
contiguous `0x20–0x2F` (32–47) via the ICW1–ICW4 sequence (with `io_wait`
settling) and masked every line (IMR=`0xffff`) until a handler is installed.
Helpers: per-line mask/unmask, `pic_send_eoi` (slave-then-master for IRQ≥8),
ISR/IRR reads via OCW3, and `pic_is_spurious()` for IRQ7/15 (no in-service bit
⇒ don't EOI). Interrupts stayed disabled here — no line is unmasked — so this
milestone can't regress the synchronous exception path.

**PIT @100 Hz (`pit.[ch]`).** PIT channel 0, mode 3 (square wave), reload
divisor `1193182 / 100`, output wired to IRQ0 — the first live hardware
interrupt. A `volatile` tick counter advances in the IRQ0 handler. Proven by
sampling the counter, `hlt`-ing until it advanced by 20 (~200 ms), and sampling
again: a dead IRQ0 would hang forever, so the test fails loudly rather than
lying. `verify.sh` parses both samples and requires B > A.

**Interrupt framework (`interrupts.[ch]`).** Generalised the direct-wired IRQ0
into a 16-entry handler table with one dispatch path:
`irq_install_handler()` (records a handler and unmasks its line),
`irq_uninstall_handler()` (mask then drop), `irq_dispatch()` (spurious filter →
registered handler → EOI), and `irq_enable()`/`irq_disable()` wrapping
`sti`/`cli`. The asm grew from one `irq0` stub to macro-generated `irq0..irq15`
+ an `irq_stub_table[]`; the IDT installs all 16 gates (lines masked until
claimed). `isr_handler`'s IRQ branch now just delegates to `irq_dispatch`; the
exception branch is untouched. The PIT was refactored onto this — `pit_init()`
registers a static `pit_irq()` via `irq_install_handler(0, …)`. Any future
driver (keyboard, etc.) attaches the same way instead of touching the PIC/IDT.

### Issues hit & fixes
- *Linker "executable stack" warning* from the first NASM object → added a
  `.note.GNU-stack` `noexec` section to every `.asm` file.
- *Commit-message heredoc mangling through nested `wsl.exe … bash -lc '…'`*
  (an apostrophe truncated the message) → write each commit message to a temp
  file and `git commit -F`, mirroring the Stage 0 file-not-heredoc workaround.

**Result:** ✅ Verified 2026-06-19. `make` warning-clean; `scripts/verify.sh`
passes all checks; PIT ticks advance through the framework; `-DEXCEPTION_TEST`
still traps `#DE` and panics with the timer running. GDT/TSS/IDT/PIC all intact.

### Next
Stage 3 (physical + virtual memory management) — NOT started until Stage 2 is
signed off. The Limine memory-map and HHDM requests are the entry point.
