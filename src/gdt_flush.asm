; Bharat OS - GDT loader (x86_64).
;
; void gdt_flush(struct gdt_ptr *ptr);
;
; System V AMD64 ABI: the first argument (ptr) arrives in RDI. We load the new
; GDT, reload the data segment registers with the kernel data selector, then
; reload CS with a far return - CS cannot be loaded with a plain MOV, so we
; fake a far return frame (CS:RIP) on the stack and execute RETFQ.

bits 64

global gdt_flush

GDT_KERNEL_CODE equ 0x08
GDT_KERNEL_DATA equ 0x10

gdt_flush:
    lgdt [rdi]                  ; load the GDT register from the descriptor

    mov ax, GDT_KERNEL_DATA     ; reload all data segment selectors
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    pop rax                     ; rax = return address (RIP) pushed by the call
    push GDT_KERNEL_CODE        ; new CS
    push rax                    ; RIP (popped first by retfq)
    retfq                       ; far return -> loads CS:RIP, flushing CS

; Mark the stack non-executable (silences the linker's executable-stack warning;
; our asm never needs an executable stack).
section .note.GNU-stack noalloc noexec nowrite progbits
