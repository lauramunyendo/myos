ENTRY(_start)

PHDRS {
    image PT_LOAD FLAGS(7);
}

SECTIONS {
    . = 1M;

    .text : ALIGN(4) {
        KEEP(*(.multiboot))
        *(.text .text.*)
    } :image

    .rodata : ALIGN(4) {
        *(.rodata .rodata.*)
    } :image

    .data : ALIGN(4) {
        *(.data .data.*)
    } :image

    .bss : ALIGN(16) {
        PROVIDE(__bss_start = .);
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(16);
        PROVIDE(__bss_end = .);
    } :image
}
