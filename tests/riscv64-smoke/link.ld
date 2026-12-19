OUTPUT_FORMAT("elf64-littleriscv")
OUTPUT_ARCH(riscv)
ENTRY(_start)

SECTIONS
{
    . = KB_LOAD_BASE + KB_VMA_OFFSET;
    _skernel = .;
    INCLUDE "kb_boot_riscv64.ld"

    .text : AT(ADDR(.text) - KB_VMA_OFFSET)
    {
        *(.text .text.*)
    }
    .rodata : AT(ADDR(.rodata) - KB_VMA_OFFSET)
    {
        *(.rodata .rodata.*)
    }
    .data : AT(ADDR(.data) - KB_VMA_OFFSET)
    {
        *(.data .data.*)
        *(.sdata .sdata.*)
    }
    _edata = .;
    .bss : AT(ADDR(.bss) - KB_VMA_OFFSET)
    {
        __bss_start = .;
        *(.bss .bss.*)
        *(.sbss .sbss.*)
        *(COMMON)
        __bss_end = .;
    }
    _ebss = .;
    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
