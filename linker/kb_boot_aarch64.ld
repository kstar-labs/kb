/*
 * kb AArch64 boot linker fragment.
 *
 * Include inside SECTIONS after the payload has set its virtual image base:
 *
 *     . = KB_LOAD_BASE + KB_VMA_OFFSET;
 *     _skernel = .;
 *     INCLUDE "kb_boot_aarch64.ld"
 *     .text : AT(ADDR(.text) - KB_VMA_OFFSET) { ... }
 *
 * Required input symbols:
 *   KB_LOAD_BASE  physical address at which the raw ARM64 Image is loaded
 *   KB_VMA_OFFSET virtual address offset (VA = PA + KB_VMA_OFFSET)
 *   _skernel      VMA of the image start; must equal KB_LOAD_BASE + KB_VMA_OFFSET
 *   _ebss         VMA end of BSS (used for the Image header image_size)
 *   __bss_start/__bss_end VMA bounds cleared by the AArch64 entry code
 *
 * The payload remains responsible for its own output sections. When
 * KB_VMA_OFFSET != 0, high sections must use AT(ADDR(section) - KB_VMA_OFFSET).
 */

/* Symbols consumed by entry.S / boot.c / ap.c. */
__kb_vma_offset = KB_VMA_OFFSET;
__kb_vma_enabled = (KB_VMA_OFFSET != 0);
__kb_load_base = KB_LOAD_BASE;
__kb_image_size = (_ebss - KB_VMA_OFFSET) - KB_LOAD_BASE;

/* Physical aliases used before MMU is enabled. */
__kb_pa_entry = kb_aarch64_entry - KB_VMA_OFFSET;
__kb_pa_el1_entry = kb_aarch64_el1_entry - KB_VMA_OFFSET;
__kb_pa_ap_entry = kb_aarch64_ap_entry - KB_VMA_OFFSET;
__kb_pa_ap_el1_entry = kb_aarch64_ap_el1_entry - KB_VMA_OFFSET;
__kb_pa_boot_info = kb_aarch64_boot_info_storage - KB_VMA_OFFSET;
__kb_pa_saved_dtb = kb_aarch64_saved_dtb - KB_VMA_OFFSET;
__kb_pa_bss_start = __bss_start - KB_VMA_OFFSET;
__kb_pa_bss_end = __bss_end - KB_VMA_OFFSET;
__kb_pa_boot_stacks = kb_aarch64_boot_stacks - KB_VMA_OFFSET;
__kb_pa_el2_stacks = kb_aarch64_el2_stacks - KB_VMA_OFFSET;
__kb_pa_boot_stack_top = kb_aarch64_boot_stacks + 16384 - KB_VMA_OFFSET;
__kb_pa_ttbr0_root = kb_aarch64_ttbr0_root - KB_VMA_OFFSET;
__kb_pa_ttbr1_root = kb_aarch64_ttbr1_root - KB_VMA_OFFSET;
__kb_pa_el1_vectors = kb_aarch64_el1_vectors - KB_VMA_OFFSET;
__kb_pa_el2_vectors = kb_aarch64_el2_vectors - KB_VMA_OFFSET;

/*
 * The raw ARM64 Image header and pre-MMU entry code come first at the
 * physical load address. Vector tables follow in .text.boot.
 */
.kb.boot.text : AT(KB_LOAD_BASE)
{
    KEEP(*(.text.boot.entry))
    KEEP(*(.text.boot))
}

.kb.boot.data ALIGN(0x1000) : AT(ALIGN(LOADADDR(.kb.boot.text) + SIZEOF(.kb.boot.text), 0x1000))
{
    KEEP(*(.data.boot))
}

ASSERT(_skernel == KB_LOAD_BASE + KB_VMA_OFFSET,
       "kb: _skernel must equal KB_LOAD_BASE + KB_VMA_OFFSET")
ASSERT(ADDR(.kb.boot.text) == _skernel,
       "kb: AArch64 boot code must start at _skernel")
ASSERT(LOADADDR(.kb.boot.text) == KB_LOAD_BASE,
       "kb: boot code must be the first physical image section")
ASSERT(kb_aarch64_image_header == _skernel,
       "kb: ARM64 Image header must start at _skernel")
ASSERT(ADDR(.kb.boot.data) - KB_VMA_OFFSET == LOADADDR(.kb.boot.data),
       "kb: boot data LMA must be VMA - KB_VMA_OFFSET")

/* 4 KiB granule, 48-bit VA domain. */
ASSERT((KB_VMA_OFFSET & 0x1FFFFF) == 0,
       "kb: KB_VMA_OFFSET must be 2 MiB aligned")
ASSERT(KB_VMA_OFFSET == 0 ||
           (KB_VMA_OFFSET >= 0xffff000000000000 &&
            ((KB_VMA_OFFSET & 0x7FFFFFFFFF) + 0x80000000 <= 0x8000000000)),
       "kb: high VMA offset must be a valid TTBR1 48-bit address whose 2 GiB direct map stays in one L0 region")

/* The initial map covers physical 0..2 GiB with Device 0..1 GiB and Normal 1..2 GiB. */
ASSERT((KB_LOAD_BASE & 0xFFF) == 0,
       "kb: KB_LOAD_BASE must be 4 KiB aligned")
ASSERT(KB_LOAD_BASE >= 0x40000000 && KB_LOAD_BASE < 0x80000000,
       "kb: KB_LOAD_BASE must be inside QEMU virt RAM")
ASSERT((_skernel - KB_VMA_OFFSET) == KB_LOAD_BASE,
       "kb: physical image start must equal KB_LOAD_BASE")
ASSERT((_ebss - KB_VMA_OFFSET) <= 0x80000000,
       "kb: image and BSS must fit in the initial physical 2 GiB map")
ASSERT((_ebss - KB_VMA_OFFSET) > KB_LOAD_BASE,
       "kb: image size must be positive")

ASSERT((__bss_start & 7) == 0 && (__bss_end & 7) == 0,
       "kb: BSS bounds must be 8-byte aligned")
ASSERT(__bss_start <= __bss_end,
       "kb: invalid BSS bounds")
