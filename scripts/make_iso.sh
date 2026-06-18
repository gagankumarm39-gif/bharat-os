#!/usr/bin/env bash
#
# Bharat OS - assemble a BIOS+UEFI bootable ISO around the kernel using Limine.
set -euo pipefail

cd "$(dirname "$0")/.."

KERNEL="build/bharat-os.elf"
ISO="bharat-os.iso"
ISO_ROOT="iso_root"

if [ ! -f "$KERNEL" ]; then
    echo "error: $KERNEL not found - build the kernel first" >&2
    exit 1
fi

# Build the Limine host install tool if it has not been built yet.
if [ ! -x "limine/limine" ]; then
    make -C limine >/dev/null
fi

# Lay out the ISO tree.
rm -rf "$ISO_ROOT"
mkdir -p "$ISO_ROOT/boot/limine" "$ISO_ROOT/EFI/BOOT"

cp "$KERNEL"                      "$ISO_ROOT/boot/bharat-os.elf"
cp limine.conf                   "$ISO_ROOT/boot/limine/limine.conf"
cp limine/limine-bios.sys        "$ISO_ROOT/boot/limine/"
cp limine/limine-bios-cd.bin     "$ISO_ROOT/boot/limine/"
cp limine/limine-uefi-cd.bin     "$ISO_ROOT/boot/limine/"
cp limine/BOOTX64.EFI            "$ISO_ROOT/EFI/BOOT/"
cp limine/BOOTIA32.EFI           "$ISO_ROOT/EFI/BOOT/"

# Create the ISO (El Torito BIOS + UEFI).
xorriso -as mkisofs \
    -R -r -J \
    -b boot/limine/limine-bios-cd.bin \
    -no-emul-boot -boot-load-size 4 -boot-info-table \
    --efi-boot boot/limine/limine-uefi-cd.bin \
    -efi-boot-part --efi-boot-image \
    --protective-msdos-label \
    "$ISO_ROOT" -o "$ISO"

# Install the Limine BIOS stage to the ISO.
./limine/limine bios-install "$ISO"

echo "Created $ISO"
