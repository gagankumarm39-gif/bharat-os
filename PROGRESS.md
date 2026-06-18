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

## Upcoming (NOT started — gated behind verified Stage 0)

| Stage | Item                                   | Status |
| ----- | -------------------------------------- | ------ |
| 1     | GDT / IDT / interrupts                 | ⬜     |
| 2     | Physical & virtual memory management   | ⬜     |
| 3     | Kernel heap                            | ⬜     |
| 4     | Scheduling / tasks                     | ⬜     |
| 5     | Filesystems                            | ⬜     |
| 6     | Networking                             | ⬜     |
| 7     | GUI                                    | ⬜     |

These remain untouched until the Stage 0 milestone is verified and signed off.
