/*
 * Bharat OS - Task State Segment.
 *
 * In long mode the TSS no longer holds a task's register state, but it is still
 * required: it supplies the stack pointers the CPU switches to on a privilege
 * change (RSP0) and the Interrupt Stack Table (IST) - up to seven known-good
 * stacks an interrupt gate can demand unconditionally.
 *
 * We use IST1 for the double-fault handler (#DF, vector 8): if the kernel stack
 * is ever corrupt or overflowed, a normal fault would fault again while pushing
 * its frame and triple-fault the machine. Forcing #DF onto its own IST stack
 * lets it run and report instead.
 */
#ifndef BHARAT_TSS_H
#define BHARAT_TSS_H

/* IST slot used by the double-fault gate (see idt.c). */
#define TSS_IST_DOUBLE_FAULT 1

/* Build the TSS (RSP0 + IST1), install its GDT descriptor, and load TR.
 * Must be called after gdt_init() - it writes into the already-loaded GDT. */
void tss_init(void);

#endif /* BHARAT_TSS_H */
