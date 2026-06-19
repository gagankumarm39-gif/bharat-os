/*
 * Bharat OS - Global Descriptor Table (implementation).
 *
 * See gdt.h for the rationale and selector layout. The descriptors below are
 * 8-byte segment descriptors. On x86_64 the CPU ignores the base and limit for
 * code/data segments (memory protection comes from paging), so what matters is:
 *   - access byte:  present | privilege level | code/data | exec/read-write
 *   - flags nibble: G (granularity), and L (long-mode code) for 64-bit code.
 */
#include <stdint.h>

#include "gdt.h"

/* One 8-byte segment descriptor, split into its packed fields. */
struct gdt_entry {
    uint16_t limit_low;     /* limit bits  0..15                         */
    uint16_t base_low;      /* base  bits  0..15                         */
    uint8_t  base_mid;      /* base  bits 16..23                         */
    uint8_t  access;        /* present, DPL, type                        */
    uint8_t  flags_limit;   /* high nibble = flags, low nibble = limit 16..19 */
    uint8_t  base_high;     /* base  bits 24..31                         */
} __attribute__((packed));

/* Operand for the LGDT instruction. */
struct gdt_ptr {
    uint16_t limit;         /* size of the table in bytes, minus one     */
    uint64_t base;          /* linear address of the table               */
} __attribute__((packed));

/* Access-byte bits. */
#define ACCESS_PRESENT  0x80
#define ACCESS_RING0    0x00
#define ACCESS_RING3    0x60
#define ACCESS_SEGMENT  0x10    /* code/data (not a system descriptor)   */
#define ACCESS_EXEC     0x08    /* code segment                          */
#define ACCESS_RW       0x02    /* readable code / writable data         */

/* Flags-nibble bits (occupy the high nibble of flags_limit). */
#define FLAG_GRAN       0x80    /* 4 KiB granularity                     */
#define FLAG_DB         0x40    /* 32-bit default operand size           */
#define FLAG_LONG       0x20    /* 64-bit code segment                   */

#define GDT_ENTRIES 5

static struct gdt_entry gdt[GDT_ENTRIES];
static struct gdt_ptr   gdtr;

/* Defined in gdt_flush.asm: lgdt + reload of CS and the data segments. */
extern void gdt_flush(struct gdt_ptr *ptr);

static void gdt_set_gate(int idx, uint8_t access, uint8_t flags) {
    /* Flat segment: base 0, limit 0xFFFFF (with 4 KiB granularity => 4 GiB,
     * irrelevant on x86_64 where the limit is ignored, but conventional). */
    gdt[idx].limit_low   = 0xFFFF;
    gdt[idx].base_low    = 0x0000;
    gdt[idx].base_mid    = 0x00;
    gdt[idx].access      = access;
    gdt[idx].flags_limit = (uint8_t)((flags & 0xF0) | 0x0F);
    gdt[idx].base_high   = 0x00;
}

void gdt_init(void) {
    /* 0x00 - null descriptor (required). */
    gdt_set_gate(0, 0, 0);

    /* 0x08 - kernel code: present, ring 0, code, readable; 64-bit. */
    gdt_set_gate(1,
                 ACCESS_PRESENT | ACCESS_RING0 | ACCESS_SEGMENT |
                 ACCESS_EXEC | ACCESS_RW,
                 FLAG_GRAN | FLAG_LONG);

    /* 0x10 - kernel data: present, ring 0, data, writable. */
    gdt_set_gate(2,
                 ACCESS_PRESENT | ACCESS_RING0 | ACCESS_SEGMENT | ACCESS_RW,
                 FLAG_GRAN | FLAG_DB);

    /* 0x18 - user code: present, ring 3, code, readable; 64-bit. */
    gdt_set_gate(3,
                 ACCESS_PRESENT | ACCESS_RING3 | ACCESS_SEGMENT |
                 ACCESS_EXEC | ACCESS_RW,
                 FLAG_GRAN | FLAG_LONG);

    /* 0x20 - user data: present, ring 3, data, writable. */
    gdt_set_gate(4,
                 ACCESS_PRESENT | ACCESS_RING3 | ACCESS_SEGMENT | ACCESS_RW,
                 FLAG_GRAN | FLAG_DB);

    gdtr.limit = (uint16_t)(sizeof(gdt) - 1);
    gdtr.base  = (uint64_t)&gdt;

    gdt_flush(&gdtr);
}
