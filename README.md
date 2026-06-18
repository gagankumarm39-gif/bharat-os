# Bharat OS

A from-scratch x86_64 operating system, booted with the
[Limine](https://github.com/limine-bootloader/limine) protocol.

> **Status:** Stage 0 — boots in QEMU and prints `Hello, Bharat OS` on both the
> serial console and the framebuffer. See [PROGRESS.md](PROGRESS.md).

## Layout

```
bharat-os/
├── src/
│   ├── kernel.c        # kernel entry point (kmain)
│   └── font8x8.h       # embedded 8x8 bitmap font (public domain)
├── linker.ld           # higher-half linker script (0xffffffff80000000)
├── limine.conf         # Limine boot configuration
├── Makefile            # build kernel + ISO
├── scripts/
│   ├── make_iso.sh     # assemble the bootable ISO
│   ├── run.sh          # launch in QEMU
│   └── verify.sh       # automated boot verification
└── limine/             # Limine v9.x binaries + host tool (cloned)
```

## Build & run

Requires: `gcc`, `ld`, `make`, `xorriso`, `qemu-system-x86_64` (WSL2 Ubuntu).

```sh
make                 # build bharat-os.iso
make run             # boot in a QEMU window (serial mirrored to stdio)
make run-serial      # boot headless, serial on stdio
./scripts/verify.sh  # automated pass/fail boot check
```

## Toolchain

Built and tested on Windows 11 + WSL2 (Ubuntu 24.04): gcc 13.3, binutils 2.42,
NASM 2.16, QEMU 8.2, xorriso 1.5.6.
