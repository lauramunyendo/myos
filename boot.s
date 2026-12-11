bits 32

; Kept for Multiboot compatibility if a Multiboot loader is used later.
section .multiboot
align 4
    dd 0x1BADB002
    dd 0x00000003
    dd -(0x1BADB002 + 0x00000003)

section .text
global _start
extern kmain
extern __bss_start
extern __bss_end

_start:
    cli

    ; Zero .bss (disk bootloader only copies the file image).
    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    xor eax, eax
    rep stosb

    mov esp, stack_top
    xor ebp, ebp
    call kmain

.hang:
    cli
    hlt
    jmp .hang

section .bss
align 16
stack_bottom:
    resb 16384
stack_top:
