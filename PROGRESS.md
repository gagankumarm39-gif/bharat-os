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

## Upcoming (NOT started — gated behind verified Stage 1)

> Note: earlier drafts numbered GDT/IDT as "Stage 1"; renumbered below so Stage 1
> is the core-I/O milestone above (matches the commit history and architecture doc).

| Stage | Item                                   | Status |
| ----- | -------------------------------------- | ------ |
| 2     | GDT / IDT / interrupts                 | ⬜     |
| 3     | Physical & virtual memory management   | ⬜     |
| 4     | Kernel heap                            | ⬜     |
| 5     | Scheduling / tasks                     | ⬜     |
| 6     | Filesystems                            | ⬜     |
| 7     | Networking                             | ⬜     |
| 8     | GUI                                    | ⬜     |

These remain untouched until the Stage 1 milestone is verified and signed off.
