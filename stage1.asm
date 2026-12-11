; MBR bootloader for MyOS.
; Loads flat kernel from LBA 1 into 0x8000, copies to 1MiB, jumps to _start.
;
; Build-time defines:
;   KERNEL_SECTORS  - sectors to read (must be <= 200)
;   KERNEL_ENTRY    - physical address of _start

bits 16
org 0x7C00

%ifndef KERNEL_SECTORS
  %define KERNEL_SECTORS 64
%endif
%ifndef KERNEL_ENTRY
  %define KERNEL_ENTRY 0x00100010
%endif

%if KERNEL_SECTORS > 200
  %error "KERNEL_SECTORS too large for single AH=42h transfer / low buffer"
%endif
; Load buffer is 0x8000; 200*512 keeps us below 0xA0000 before Mode 13h.

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    cld

    mov [boot_drive], dl

    ; Disk reset
    xor ah, ah
    mov dl, [boot_drive]
    int 0x13

    ; LBA read into 0x0000:0x8000
    mov ah, 0x42
    mov dl, [boot_drive]
    mov si, dap
    int 0x13
    jc disk_error

    ; VGA Mode 13h: 320x200x256 for the simple GUI
    mov ax, 0x0013
    int 0x10

    ; Fast A20 gate
    in al, 0x92
    or al, 2
    out 0x92, al

    cli
    lgdt [gdt_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:pm_entry

bits 32
pm_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x00090000

    mov esi, 0x00008000
    mov edi, 0x00100000
    mov ecx, (KERNEL_SECTORS * 512) / 4
    rep movsd

    mov eax, KERNEL_ENTRY
    jmp eax

bits 16
disk_error:
    mov si, err_msg
.print:
    lodsb
    test al, al
    jz .hang
    mov ah, 0x0E
    mov bh, 0
    int 0x10
    jmp .print
.hang:
    hlt
    jmp .hang

err_msg db "MyOS: disk read failed", 0
boot_drive db 0

align 4
dap:
    db 0x10
    db 0
    dw KERNEL_SECTORS
    dw 0x8000
    dw 0x0000
    dq 1

align 8
gdt:
    dq 0
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
gdt_end:

gdt_desc:
    dw gdt_end - gdt - 1
    dd gdt

times 510 - ($ - $$) db 0
dw 0xAA55
