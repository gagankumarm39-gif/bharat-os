/*
 * Bharat OS - Task State Segment (implementation).
 *
 * See tss.h. The 64-bit TSS is 104 bytes; its descriptor is a 16-byte system
 * descriptor that lives in the GDT (written by gdt_set_tss). After the
 * descriptor is in place we load the task register with LTR.
 */
#include <stdint.h>

#include "tss.h"
#include "gdt.h"
#include "string.h"

/* The 64-bit TSS layout (Intel SDM Vol.3, "64-Bit Mode TSS"). */
struct tss {
    uint32_t reserved0;
    uint64_t rsp0;          /* stack on transition to ring 0          */
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];        /* IST1..IST7 (ist[0] == IST1)            */
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iopb_offset;   /* I/O permission bitmap offset           */
} __attribute__((packed));

static struct tss tss;

/* Dedicated stacks. Static, 16 KiB, 16-byte aligned per the SysV ABI. */
#define KSTACK_SIZE  16384
#define DFSTACK_SIZE 16384
static uint8_t kstack[KSTACK_SIZE]   __attribute__((aligned(16)));
static uint8_t df_stack[DFSTACK_SIZE] __attribute__((aligned(16)));

static inline void load_tr(uint16_t selector) {
    __asm__ volatile("ltr %w0" : : "r"(selector));
}

void tss_init(void) {
    memset(&tss, 0, sizeof(tss));

    /* Ring-0 stack (used once user mode exists; harmless to set now). */
    tss.rsp0 = (uint64_t)(kstack + KSTACK_SIZE);

    /* IST1: the double-fault handler's private stack (top, grows down). */
    tss.ist[TSS_IST_DOUBLE_FAULT - 1] = (uint64_t)(df_stack + DFSTACK_SIZE);

    /* No I/O permission bitmap: point past the end of the segment. */
    tss.iopb_offset = (uint16_t)sizeof(tss);

    gdt_set_tss((uint64_t)&tss, (uint32_t)(sizeof(tss) - 1));
    load_tr(GDT_SEL_TSS);
}
