#!/usr/bin/env bash
#
# Bharat OS - automated boot verification.
#
# Boots the ISO headless, captures the serial console, grabs a framebuffer
# screenshot over QMP, then asserts that:
#   1. the serial console printed "Hello, Bharat OS", and
#   2. the framebuffer was actually drawn to (non-black pixels present).
set -euo pipefail

cd "$(dirname "$0")/.."

ISO="bharat-os.iso"
SERIAL_LOG="build/serial.log"
SHOT="build/framebuffer.ppm"
QMP_SOCK="build/qmp.sock"

mkdir -p build
rm -f "$SERIAL_LOG" "$SHOT" "$QMP_SOCK"

echo "[verify] launching QEMU (headless)..."
qemu-system-x86_64 \
    -M q35 -m 512M \
    -cdrom "$ISO" -boot d \
    -display none \
    -serial "file:$SERIAL_LOG" \
    -qmp "unix:$QMP_SOCK,server,nowait" \
    -no-reboot &
QEMU_PID=$!

cleanup() { kill "$QEMU_PID" 2>/dev/null || true; }
trap cleanup EXIT

# Give the kernel time to boot and draw, then screenshot via QMP.
sleep 4

python3 - "$QMP_SOCK" "$SHOT" <<'PY'
import socket, json, sys, time
sock_path, shot = sys.argv[1], sys.argv[2]
s = socket.socket(socket.AF_UNIX)
for _ in range(50):
    try:
        s.connect(sock_path); break
    except OSError:
        time.sleep(0.1)
f = s.makefile("rw")
f.readline()                                   # QMP greeting
def cmd(obj):
    f.write(json.dumps(obj) + "\r\n"); f.flush()
    while True:
        line = f.readline()
        if not line:
            return None
        msg = json.loads(line)
        if "return" in msg or "error" in msg:
            return msg
cmd({"execute": "qmp_capabilities"})
r = cmd({"execute": "screendump", "arguments": {"filename": shot}})
print("[verify] screendump:", r)
PY

sleep 1
cleanup
trap - EXIT
sleep 0.5

echo
echo "===================== serial console ====================="
cat "$SERIAL_LOG" || true
echo "=========================================================="
echo

PASS=1

if grep -q "Hello, Bharat OS" "$SERIAL_LOG"; then
    echo "[PASS] serial console printed 'Hello, Bharat OS'"
else
    echo "[FAIL] serial console did not contain 'Hello, Bharat OS'"
    PASS=0
fi

# Stage 2 (1/6): the kernel survives loading its own GDT and reloading CS/segs.
# (A bad GDT triple-faults before this line ever prints.)
if grep -q "\[cpu\] GDT loaded" "$SERIAL_LOG"; then
    echo "[PASS] kernel GDT loaded (segments reloaded, boot survived)"
else
    echo "[FAIL] serial console did not contain '[cpu] GDT loaded'"
    PASS=0
fi

# Stage 2 (2/6): TSS+IST loaded and LTR succeeded (a bad TSS descriptor #GPs).
if grep -q "\[cpu\] TSS + IST loaded" "$SERIAL_LOG"; then
    echo "[PASS] kernel TSS + IST loaded (LTR succeeded)"
else
    echo "[FAIL] serial console did not contain '[cpu] TSS + IST loaded'"
    PASS=0
fi

# Stage 2 (2/6): IDT installed with exception gates (lidt survived).
if grep -q "\[cpu\] IDT loaded" "$SERIAL_LOG"; then
    echo "[PASS] kernel IDT loaded (32 exception vectors)"
else
    echo "[FAIL] serial console did not contain '[cpu] IDT loaded'"
    PASS=0
fi

# Stage 2 (3/6): PICs remapped to 0x20-0x2F with every IRQ masked (IMR=0xffff).
if grep -q "\[irq\] PIC remapped to 0x20-0x2F, IMR=0xffff" "$SERIAL_LOG"; then
    echo "[PASS] 8259 PIC remapped to 0x20-0x2F, all IRQs masked"
else
    echo "[FAIL] serial console did not confirm PIC remap (IMR=0xffff)"
    PASS=0
fi

# Stage 2 (4/6): PIT @100Hz initialised and interrupts enabled.
if grep -q "\[time\] PIT initialised at 100 Hz" "$SERIAL_LOG"; then
    echo "[PASS] PIT initialised at 100 Hz"
else
    echo "[FAIL] serial console did not contain PIT init marker"
    PASS=0
fi

if grep -q "\[irq\] interrupts enabled (sti)" "$SERIAL_LOG"; then
    echo "[PASS] interrupts enabled (sti), IRQ0 unmasked"
else
    echo "[FAIL] serial console did not contain the sti marker"
    PASS=0
fi

# Stage 2 (4/6): prove the tick counter advanced => IRQ0 actually fired.
TA=$(grep -oE "tick sample A: [0-9]+" "$SERIAL_LOG" | grep -oE "[0-9]+$")
TB=$(grep -oE "tick sample B: [0-9]+" "$SERIAL_LOG" | grep -oE "[0-9]+$")
if [ -n "$TA" ] && [ -n "$TB" ] && [ "$TB" -gt "$TA" ]; then
    echo "[PASS] PIT tick counter advanced: A=$TA -> B=$TB (IRQ0 firing)"
else
    echo "[FAIL] PIT tick counter did not advance (A='$TA' B='$TB')"
    PASS=0
fi

if [ -f "$SHOT" ]; then
    # Count distinct non-black bytes in the PPM body as a proxy for "drew something".
    NONBLACK=$(python3 - "$SHOT" <<'PY'
import sys
data = open(sys.argv[1], "rb").read()
# Skip the PPM header (3 whitespace-separated tokens after magic).
i, tok = 0, 0
while tok < 4 and i < len(data):
    if data[i] in b" \t\n\r":
        tok += 1
    i += 1
body = data[i:]
print(sum(1 for b in body if b != 0))
PY
)
    echo "[info] framebuffer screenshot saved to $SHOT ($NONBLACK non-black bytes)"
    if [ "$NONBLACK" -gt 1000 ]; then
        echo "[PASS] framebuffer was drawn to (non-black pixels present)"
    else
        echo "[FAIL] framebuffer appears blank"
        PASS=0
    fi
else
    echo "[FAIL] no framebuffer screenshot captured"
    PASS=0
fi

# Stage 3 (4/6): the kernel built its own PML4 and switched CR3 onto it. If the
# CR3 read-back had disagreed, or any live address failed to resolve in the new
# tables, the kernel would have panicked before printing this marker.
if grep -q "CR3 switch verified: running on kernel-owned page tables" "$SERIAL_LOG"; then
    echo "[PASS] CR3 switched to kernel-owned PML4 (transition verified)"
else
    echo "[FAIL] serial console did not confirm the CR3 transition"
    PASS=0
fi

# The VMM self-test runs twice: once on Limine's tables (3/6) and again after
# the CR3 switch (4/6). Two passes prove map/unmap/translate work on the
# kernel's own page tables, not just the ones it inherited.
VMM_OK=$(grep -c "\[vmm\] self-test OK" "$SERIAL_LOG" || true)
if [ "$VMM_OK" -ge 2 ]; then
    echo "[PASS] VMM self-test passed on kernel-owned tables (post-CR3-switch)"
else
    echo "[FAIL] VMM self-test did not pass after the CR3 switch (count=$VMM_OK)"
    PASS=0
fi

# Stage 3 (5/6): the dedicated #PF handler fired on a deliberately-unmapped
# access. A handler that never ran (or wrong vector wiring) would not print this.
if grep -q "\*\*\* PAGE FAULT (#PF) \*\*\*" "$SERIAL_LOG"; then
    echo "[PASS] dedicated #PF handler fired on the injected fault"
else
    echo "[FAIL] no '*** PAGE FAULT (#PF) ***' marker (handler did not fire)"
    PASS=0
fi

# CR2 read in the handler equals the faulting address the test set up.
if grep -q "\[pf\] test: CR2 matches expected" "$SERIAL_LOG"; then
    echo "[PASS] CR2 matched the faulting address"
else
    echo "[FAIL] CR2 did not match the faulting address"
    PASS=0
fi

# The decoded error-code bits (present/write/user/rsvd/instr) matched.
if grep -q "\[pf\] test: error bits match expected" "$SERIAL_LOG"; then
    echo "[PASS] decoded page-fault error bits were correct"
else
    echo "[FAIL] decoded page-fault error bits were wrong"
    PASS=0
fi

# The handler healed the fault, the access retried, and the test cleaned up.
if grep -q "\[vmm\] page-fault self-test OK" "$SERIAL_LOG"; then
    echo "[PASS] #PF recovered and faulting access retried successfully"
else
    echo "[FAIL] page-fault self-test did not complete"
    PASS=0
fi

# The PIT must keep ticking after the #PF was taken and handled.
PFA=$(grep -oE "tick after #PF: [0-9]+ -> [0-9]+" "$SERIAL_LOG" | grep -oE "[0-9]+" | head -1)
PFB=$(grep -oE "tick after #PF: [0-9]+ -> [0-9]+" "$SERIAL_LOG" | grep -oE "[0-9]+" | tail -1)
if [ -n "$PFA" ] && [ -n "$PFB" ] && [ "$PFB" -gt "$PFA" ]; then
    echo "[PASS] PIT still firing after #PF: $PFA -> $PFB"
else
    echo "[FAIL] PIT did not advance after #PF (A='$PFA' B='$PFB')"
    PASS=0
fi

# Stage 4 (1/6): the heap arena grew on demand by several pages. A failed grow
# (PMM/VMM wiring wrong, or VA window collision) would not print this.
if grep -q "\[heap\] self-test: grew" "$SERIAL_LOG"; then
    echo "[PASS] heap arena grew on demand (PMM frames mapped via VMM)"
else
    echo "[FAIL] heap arena did not grow (no '[heap] self-test: grew' marker)"
    PASS=0
fi

# Each new page resolved through translate_page() and the write was confirmed in
# physical memory via the HHDM view of the backing frame.
if grep -q "\[heap\] self-test: page .* write verified" "$SERIAL_LOG"; then
    echo "[PASS] heap pages translate + HHDM-confirmed writes reached RAM"
else
    echo "[FAIL] heap page writes not confirmed via translate/HHDM"
    PASS=0
fi

# A store straddling a page boundary succeeded - the arena is virtually
# contiguous across distinct backing frames.
if grep -q "\[heap\] self-test: cross-page write" "$SERIAL_LOG"; then
    echo "[PASS] heap cross-page write succeeded (arena VA-contiguous)"
else
    echo "[FAIL] heap cross-page write did not succeed"
    PASS=0
fi

# Overall heap arena self-test verdict.
if grep -q "\[heap\] self-test OK" "$SERIAL_LOG"; then
    echo "[PASS] heap arena self-test passed"
else
    echo "[FAIL] heap arena self-test did not complete"
    PASS=0
fi

# Stage 4 (2/6): kmalloc handed out 16-aligned, writable blocks.
if grep -q "\[kmalloc\] self-test: .* 16-aligned + writable" "$SERIAL_LOG"; then
    echo "[PASS] kmalloc allocations 16-aligned and writable"
else
    echo "[FAIL] kmalloc alignment/writability check missing"
    PASS=0
fi

# Allocations were unique and non-overlapping (no metadata/range corruption).
if grep -q "\[kmalloc\] self-test: all .* unique + non-overlapping" "$SERIAL_LOG"; then
    echo "[PASS] kmalloc allocations unique + non-overlapping"
else
    echo "[FAIL] kmalloc uniqueness/non-overlap check missing"
    PASS=0
fi

# Automatic arena growth fired when no free block satisfied a request.
if grep -q "\[kmalloc\] self-test: forced expansion, heap_grow invoked" "$SERIAL_LOG"; then
    echo "[PASS] kmalloc grew the heap automatically (heap_grow invoked)"
else
    echo "[FAIL] kmalloc did not trigger automatic heap growth"
    PASS=0
fi

# Earlier allocations survived the expansion intact.
if grep -q "\[kmalloc\] self-test: earlier allocations intact after expansion" "$SERIAL_LOG"; then
    echo "[PASS] kmalloc allocations valid after heap expansion"
else
    echo "[FAIL] kmalloc allocations corrupted across expansion"
    PASS=0
fi

# Overall kmalloc self-test verdict.
if grep -q "\[kmalloc\] self-test OK" "$SERIAL_LOG"; then
    echo "[PASS] kmalloc first-fit allocator self-test passed"
else
    echo "[FAIL] kmalloc self-test did not complete"
    PASS=0
fi

# Stage 4 (3/6): a freed block was reclaimed by a later allocation.
if grep -q "\[kfree\] self-test: reuse -" "$SERIAL_LOG"; then
    echo "[PASS] kfree memory reuse confirmed (freed block reclaimed)"
else
    echo "[FAIL] kfree memory reuse not observed"
    PASS=0
fi

# Adjacent frees coalesced into a single larger block.
if grep -q "\[kfree\] self-test: coalesce -" "$SERIAL_LOG"; then
    echo "[PASS] kfree coalescing confirmed (adjacent blocks merged)"
else
    echo "[FAIL] kfree coalescing not observed"
    PASS=0
fi

# Alloc/free stress completed with no corruption and no leak.
if grep -q "\[kfree\] self-test: stress .* no corruption, no leak" "$SERIAL_LOG"; then
    echo "[PASS] kfree stress cycles clean (no corruption, no leak)"
else
    echo "[FAIL] kfree stress test did not pass cleanly"
    PASS=0
fi

# The arena still grows on demand after frees/coalescing.
if grep -q "\[kfree\] self-test: expansion still works" "$SERIAL_LOG"; then
    echo "[PASS] heap expansion still works after frees"
else
    echo "[FAIL] heap expansion broken after frees"
    PASS=0
fi

# Overall kfree self-test verdict.
if grep -q "\[kfree\] self-test OK" "$SERIAL_LOG"; then
    echo "[PASS] kfree + coalescing self-test passed"
else
    echo "[FAIL] kfree self-test did not complete"
    PASS=0
fi

# Stage 4 (4/6): the full-arena integrity walk (heap_check) passed - every
# block's header/footer magic + mirrored size, contiguous tiling, the
# no-adjacent-free invariant, and free-list/used-counter agreement all held.
if grep -q "\[heapdiag\] integrity walk OK" "$SERIAL_LOG"; then
    echo "[PASS] heap integrity walk passed (corruption detection clean)"
else
    echo "[FAIL] heap integrity walk did not pass"
    PASS=0
fi

# heap_stats() reported a coherent snapshot (live counts, free bytes, frag %).
if grep -q "\[heapdiag\] stats: .* frag .*%" "$SERIAL_LOG"; then
    echo "[PASS] heap_stats reported allocator statistics + fragmentation"
else
    echo "[FAIL] heap_stats did not report statistics"
    PASS=0
fi

# largest_free_block() matched stats and a request of that size reused an
# existing block without growing the arena.
if grep -q "\[heapdiag\] largest free block .* reused without growth" "$SERIAL_LOG"; then
    echo "[PASS] largest_free_block satisfied without arena growth"
else
    echo "[FAIL] largest_free_block check missing"
    PASS=0
fi

# The live/lifetime counters tracked an alloc/free pair exactly.
if grep -q "\[heapdiag\] counters: alloc/free pair tracked correctly" "$SERIAL_LOG"; then
    echo "[PASS] allocator statistics counters tracked alloc/free"
else
    echo "[FAIL] allocator statistics counters did not track alloc/free"
    PASS=0
fi

# heap_dump() emitted the live arena layout + summary.
if grep -q "\[heap dump\] stats:" "$SERIAL_LOG"; then
    echo "[PASS] heap_dump produced an arena dump"
else
    echo "[FAIL] heap_dump did not produce an arena dump"
    PASS=0
fi

# Overall diagnostics self-test verdict.
if grep -q "\[heapdiag\] self-test OK" "$SERIAL_LOG"; then
    echo "[PASS] heap diagnostics + introspection self-test passed"
else
    echo "[FAIL] heap diagnostics self-test did not complete"
    PASS=0
fi

echo
if [ "$PASS" -eq 1 ]; then
    echo "[verify] STAGE 0 VERIFIED: bootable Hello World confirmed."
    exit 0
else
    echo "[verify] verification FAILED."
    exit 1
fi
