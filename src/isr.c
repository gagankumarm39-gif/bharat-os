/*
 * Bharat OS - exception dispatch.
 *
 * isr_handler() is the single C entry point for vectors 0..31. For now every
 * CPU exception is fatal: we print a full register dump (to serial + screen)
 * and then panic. IRQ handling (vectors >= 32) is wired up in a later Stage 2
 * milestone; if one somehow arrives here it is reported the same way.
 */
#include <stdint.h>

#include "isr.h"
#include "kprintf.h"
#include "panic.h"
#include "interrupts.h"
#include "vmm.h"

static const char *const exception_names[32] = {
    "Divide-by-Zero (#DE)",
    "Debug (#DB)",
    "Non-Maskable Interrupt",
    "Breakpoint (#BP)",
    "Overflow (#OF)",
    "Bound Range Exceeded (#BR)",
    "Invalid Opcode (#UD)",
    "Device Not Available (#NM)",
    "Double Fault (#DF)",
    "Coprocessor Segment Overrun",
    "Invalid TSS (#TS)",
    "Segment Not Present (#NP)",
    "Stack-Segment Fault (#SS)",
    "General Protection Fault (#GP)",
    "Page Fault (#PF)",
    "Reserved",
    "x87 Floating-Point (#MF)",
    "Alignment Check (#AC)",
    "Machine Check (#MC)",
    "SIMD Floating-Point (#XM)",
    "Virtualization (#VE)",
    "Control Protection (#CP)",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved",
    "Hypervisor Injection (#HV)",
    "VMM Communication (#VC)",
    "Security Exception (#SX)",
    "Reserved",
};

void isr_handler(struct registers *r) {
    /* Hardware IRQs (PIC-remapped to vectors 32..47) go through the IRQ
     * framework: spurious filtering, registered-handler dispatch, then EOI.
     * An interrupt gate already cleared IF, so this runs without nesting. */
    if (r->vector >= 32 && r->vector <= 47) {
        irq_dispatch(r);
        return;
    }

    /* Page faults (#PF, vector 14) have their own handler: it reads CR2, decodes
     * the error code, and emits VMM fault diagnostics. It may return (the boot
     * self-test arms a recoverable fault) or panic (any real fault). Every other
     * exception keeps the generic fatal path below. */
    if (r->vector == 14) {
        vmm_handle_page_fault(r);
        return;
    }

    /* Vectors 0..31: CPU exceptions - fatal. */
    const char *name = r->vector < 32 ? exception_names[r->vector]
                                      : "Unknown interrupt";

    kprintf("\n*** CPU EXCEPTION ***\n");
    kprintf("vector = %lu  (%s)\n", r->vector, name);
    kprintf("error  = 0x%lx\n", r->error_code);
    kprintf("RIP=%p  CS=0x%lx  RFLAGS=0x%lx\n",
            (void *)r->rip, r->cs, r->rflags);
    kprintf("RSP=%p  SS=0x%lx\n", (void *)r->rsp, r->ss);
    kprintf("RAX=0x%016lx RBX=0x%016lx RCX=0x%016lx RDX=0x%016lx\n",
            r->rax, r->rbx, r->rcx, r->rdx);
    kprintf("RSI=0x%016lx RDI=0x%016lx RBP=0x%016lx\n",
            r->rsi, r->rdi, r->rbp);
    kprintf("R8 =0x%016lx R9 =0x%016lx R10=0x%016lx R11=0x%016lx\n",
            r->r8, r->r9, r->r10, r->r11);
    kprintf("R12=0x%016lx R13=0x%016lx R14=0x%016lx R15=0x%016lx\n",
            r->r12, r->r13, r->r14, r->r15);

    panic("unhandled CPU exception %lu (%s) at %p",
          r->vector, name, (void *)r->rip);
}
