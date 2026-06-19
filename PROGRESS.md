# Bharat OS — Progress Tracker

A from-scratch x86_64 operating system. This file tracks high-level milestones.

Legend: ✅ done · 🚧 in progress · ⬜ not started

---

## Phase 0 — Environment Setup ✅

Host: Windows 11 + WSL2 (Ubuntu 24.04).

| Tool   | Status | Notes                          |
| ------ | ------ | ------------------------------ |
| GCC    | ✅     | gcc 13.3.0 (Ubuntu 24.04)      |
| NASM   | ✅     | 2.16.01                        |
| LD     | ✅     | GNU ld (binutils) 2.42         |
| Git    | ✅     | 2.43.0                         |
| QEMU   | ✅     | qemu-system-x86_64 8.2.2       |
| xorriso| ✅     | 1.5.6 (ISO authoring)          |
| mtools | ✅     | 4.0.43                         |

Phase 0 complete — toolchain verified end to end.

---

## Stage 0 — Bootable "Hello, Bharat OS" ✅

Goal: boot in QEMU and display `Hello, Bharat OS` on **both** the serial
console and the framebuffer.

| Step | Item                                   | Status |
| ---- | -------------------------------------- | ------ |
| 1    | Repository scaffold in `~/bharat-os`   | ✅     |
| 2    | Fetch & configure Limine (v9.x)        | ✅     |
| 3    | Higher-half linker script              | ✅     |
| 4    | Minimal kernel entry point             | ✅     |
| 5    | Makefile                               | ✅     |
| 6    | ISO build process                      | ✅     |
| 7    | QEMU launch script                     | ✅     |
| 8    | Build & verify bootable image          | ✅     |

**Boot path:** Limine (BIOS/UEFI) → higher-half ELF kernel @
`0xffffffff80000000` → `kmain()` → serial + framebuffer output → halt.

---

## Stage 1 — Core kernel I/O (serial · framebuffer · console · kprintf · panic) ✅

Goal: turn the Stage 0 one-shot boot output into reusable subsystems, then build
formatted output and a fatal-error path on top.

| Step | Item                                              | Status |
| ---- | ------------------------------------------------- | ------ |
| 1    | Modularize Stage 0 → `serial` / `fb` / `string`   | ✅     |
| 2    | `console` subsystem (fb region + serial mirror,   | ✅     |
|      | cursor, wrap, `\n \r \t \b`, scrolling)           |        |
| 3    | `kprintf` (`%c %s %d %i %u %x %X %p %%`, width,    | ✅     |
|      | zero-pad, `l`/`ll`/`z` lengths) + `kvprintf`      |        |
| 4    | `panic()` — red screen + serial dump + halt       | ✅     |

**Output path:** `kprintf` → `console` → { `fb` (framebuffer region) + `serial`
(COM1 mirror) }. The Stage 0 splash (tricolour bands + "Hello, Bharat OS"
banner) is preserved; boot logs now scroll in a console region below it.
Verified in QEMU: clean build (no warnings), serial + framebuffer output, and
the `-DPANIC_TEST` build confirms the panic path.

---

## Stage 2 — CPU control & interrupts (GDT · TSS/IST · IDT · exceptions · PIC · PIT · IRQ framework) ✅

Goal: take ownership of the CPU's protection and interrupt machinery from
Limine, catch faults instead of triple-faulting, and stand up a reusable
hardware-interrupt path with a working timer tick.

| Step | Item                                                      | Commit    | Status |
| ---- | --------------------------------------------------------- | --------- | ------ |
| 1/6  | `io.h` port helpers + flat ring-0 **GDT** + NASM build     | `9bbbef3` | ✅     |
| 2/6  | **TSS + IST**, **IDT**, exception ISR stubs + dispatch,    | `62835f5` | ✅     |
|      | `-DEXCEPTION_TEST` fault injection                          |           |        |
| 3/6  | **8259 PIC remap** (0x20–0x2F), mask/EOI, spurious detect  | `11faaf1` | ✅     |
| 4/6  | **PIT @100 Hz**, IRQ0 handler, tick counter, `sti`         | `060df1e` | ✅     |
| 5/6  | **Interrupt framework** (registration table + dispatch),   | `0bb6df4` | ✅     |
|      | refactor PIT onto it                                        |           |        |
| 6/6  | Documentation (this update)                                 | —         | ✅     |

**Interrupt path:** `irq0..irq15` stubs (`isr_stubs.asm`) → `isr_handler()` →
`irq_dispatch()` → registered handler → EOI. CPU exceptions (vectors 0–31) take
a separate fatal path: stub → `isr_handler()` → register dump → `panic()`.
Selector layout: null, kernel code `0x08`, kernel data `0x10`, user code `0x18`,
user data `0x20` (reserved), TSS `0x28`. `#DF` runs on IST1.

Verified in QEMU: warning-clean build; `scripts/verify.sh` passes all checks
(banner, GDT, TSS+IST, IDT, PIC remap, PIT init, `sti`, tick counter A→B
advance, framebuffer); `-DEXCEPTION_TEST` confirms divide-by-zero (#DE) traps
and panics, with the timer still running.

New modules: `io.h`, `gdt.[ch]` + `gdt_flush.asm`, `tss.[ch]`, `idt.[ch]`,
`isr.[ch]` + `isr_stubs.asm`, `pic.[ch]`, `pit.[ch]`, `interrupts.[ch]`.

---

## Upcoming (NOT started — gated behind verified Stage 2)

| Stage | Item                                   | Status |
| ----- | -------------------------------------- | ------ |
| 3     | Physical & virtual memory management   | ⬜     |
| 4     | Kernel heap                            | ⬜     |
| 5     | Scheduling / tasks                     | ⬜     |
| 6     | Filesystems                            | ⬜     |
| 7     | Networking                             | ⬜     |
| 8     | GUI                                    | ⬜     |

These remain untouched until the Stage 2 milestone is verified and signed off.
