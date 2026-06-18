#!/usr/bin/env bash
#
# Bharat OS - launch the ISO in QEMU.
#
#   ./scripts/run.sh              Graphical window, serial mirrored to stdio.
#   ./scripts/run.sh --headless   No window (-display none), serial on stdio.
#
# Any extra arguments are passed straight through to QEMU.
set -euo pipefail

cd "$(dirname "$0")/.."

ISO="bharat-os.iso"

QEMU_ARGS=(
    -M q35
    -m 512M
    -cdrom "$ISO"
    -boot d
    -serial stdio
    -no-reboot
)

if [ "${1:-}" = "--headless" ]; then
    QEMU_ARGS+=(-display none)
    shift
fi

exec qemu-system-x86_64 "${QEMU_ARGS[@]}" "$@"
