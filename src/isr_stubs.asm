; Bharat OS - exception ISR stubs (x86_64, vectors 0..31).
;
; Each vector gets a tiny stub that normalises the stack into one shape and
; jumps to isr_common, which saves the general-purpose registers, calls the C
; dispatcher isr_handler(struct registers *), restores, and returns with IRETQ.
;
; The CPU pushes an error code for some vectors (8, 10-14, 17, 21, 29, 30) and
; not for others. The NOERR stubs push a dummy 0 so every frame is identical.

bits 64

extern isr_handler

%macro ISR_NOERR 1
global isr%1
isr%1:
    push qword 0            ; dummy error code
    push qword %1           ; vector number
    jmp isr_common
%endmacro

%macro ISR_ERR 1
global isr%1
isr%1:
    push qword %1           ; vector number (CPU already pushed error code)
    jmp isr_common
%endmacro

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31

; Hardware IRQ stubs 0..15, remapped to vectors 32..47. The PIC never pushes an
; error code, so each pushes a dummy 0 to keep the frame identical to the
; exception stubs.
%macro IRQ 1
global irq%1
irq%1:
    push qword 0            ; dummy error code
    push qword (32 + %1)    ; vector number (IRQ%1)
    jmp isr_common
%endmacro

IRQ 0
IRQ 1
IRQ 2
IRQ 3
IRQ 4
IRQ 5
IRQ 6
IRQ 7
IRQ 8
IRQ 9
IRQ 10
IRQ 11
IRQ 12
IRQ 13
IRQ 14
IRQ 15

; Common tail: build struct registers on the stack, dispatch, unwind, IRETQ.
isr_common:
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    cld                     ; SysV ABI: DF clear on entry to C
    mov rdi, rsp            ; arg0 = struct registers *
    call isr_handler

    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax

    add rsp, 16             ; discard vector + error code
    iretq

; Tables of stub entry points, consumed by idt_init() to fill the IDT.
section .data
global isr_stub_table
isr_stub_table:
%assign vec 0
%rep 32
    dq isr %+ vec
%assign vec vec+1
%endrep

global irq_stub_table
irq_stub_table:
%assign n 0
%rep 16
    dq irq %+ n
%assign n n+1
%endrep

; Non-executable stack note (keeps the linker warning-clean).
section .note.GNU-stack noalloc noexec nowrite progbits
