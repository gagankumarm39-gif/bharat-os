# Bharat OS - Stage 0 build system
#
#   make            Build the bootable ISO (default).
#   make kernel     Build only the kernel ELF.
#   make run        Build the ISO and boot it in QEMU (graphical).
#   make run-serial Build and boot headless, serial on stdio.
#   make clean      Remove all build artefacts.

KERNEL := build/bharat-os.elf
ISO    := bharat-os.iso

CC  := gcc
LD  := ld
ASM := nasm

# Assembler: 64-bit ELF objects with DWARF debug info.
ASMFLAGS := -f elf64 -g -F dwarf

# Preprocessor: header search path + automatic dependency tracking.
CPPFLAGS := -I src -I limine -MMD -MP

# Freestanding x86_64 kernel code generation.
CFLAGS := \
	-g -O2 -pipe \
	-Wall -Wextra -std=gnu11 \
	-ffreestanding \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-PIC \
	-ffunction-sections \
	-fdata-sections \
	-m64 \
	-march=x86-64 \
	-mno-80387 \
	-mno-mmx \
	-mno-sse \
	-mno-sse2 \
	-mno-red-zone \
	-mcmodel=kernel

LDFLAGS := \
	-m elf_x86_64 \
	-nostdlib \
	-static \
	-z max-page-size=0x1000 \
	--gc-sections \
	-T linker.ld

CFILES   := $(shell find src -name '*.c')
ASMFILES := $(shell find src -name '*.asm')
OBJ      := $(CFILES:.c=.o) $(ASMFILES:.asm=.o)
DEPS     := $(CFILES:.c=.d)

.PHONY: all kernel iso run run-serial clean

all: $(ISO)

kernel: $(KERNEL)

$(KERNEL): $(OBJ) linker.ld
	mkdir -p build
	$(LD) $(OBJ) $(LDFLAGS) -o $@

-include $(DEPS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

src/%.o: src/%.asm
	$(ASM) $(ASMFLAGS) $< -o $@

$(ISO): $(KERNEL) limine.conf scripts/make_iso.sh
	./scripts/make_iso.sh

iso: $(ISO)

run: $(ISO)
	./scripts/run.sh

run-serial: $(ISO)
	./scripts/run.sh --headless

clean:
	rm -rf build $(ISO) iso_root
	find src -name '*.o' -delete
	find src -name '*.d' -delete
