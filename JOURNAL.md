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
