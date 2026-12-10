bits 32

section .multiboot
align 4
dd 0x1BADB002              ; magic number the loader looks for
dd 0x00000000              ; flags
dd -(0x1BADB002)           ; checksum

section .text
global _start
extern kmain

_start:
    mov esp, stack_top     ; set up a stack for C code
    call kmain
.hang:
    cli
    hlt
    jmp .hang

section .bss
align 16
stack_bottom:
    resb 16384             ; 16 KB stack
stack_top:
