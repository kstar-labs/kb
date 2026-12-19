OUTPUT_FORMAT("elf64-littleaarch64")
OUTPUT_ARCH(aarch64)
ENTRY(_start)

SECTIONS
{
    . = KB_LOAD_BASE + KB_VMA_OFFSET;
    _skernel = .;
    INCLUDE "kb_boot_aarch64.ld"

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
    }
    _edata = .;
    .bss : AT(ADDR(.bss) - KB_VMA_OFFSET)
    {
        __bss_start = .;
        *(.bss .bss.*)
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
