/*
 * kb x86_64 Multiboot1 引导入口。
 *
 * QEMU 以 32 位保护模式进入 _start，magic 在 EAX、Multiboot info 物理
 * 地址在 EBX。启动阶段始终在物理地址下运行；开分页后切换到链接 VMA。
 *
 * 地址模型：
 *   PA_BASE   = 物理加载基址（KB_LOAD_BASE）
 *   VA_OFFSET = 高地址偏移（KB_VMA_OFFSET）
 *   VA_BASE   = PA_BASE + VA_OFFSET
 *
 * 链接脚本把整个镜像链接到 VA_BASE，并给高地址段设置物理 LMA。链接器
 * 碎片 kb_boot.ld 提供 __kb_vma_offset 和一组 __kb_pa_* 物理别名。
 * 分页前的绝对引用只使用 __kb_pa_*；分页后才使用高 VMA 符号。
 */

#include "kb/config.h"

.set KB_MB_MAGIC,       0x1BADB002
.set KB_MB_FLAGS,       0x00010002 /* bit1: memory info | bit16: address fields */
.set KB_MB_CHECKSUM,    -(KB_MB_MAGIC + KB_MB_FLAGS)

.set KB_CR0_PE,         0x00000001
.set KB_CR0_MP,         0x00000002
.set KB_CR0_EM,         0x00000004
.set KB_CR0_TS,         0x00000008
.set KB_CR0_NE,         0x00000020
.set KB_CR0_NW,         0x20000000
.set KB_CR0_CD,         0x40000000
.set KB_CR0_PG,         0x80000000
.set KB_CR4_PAE,        0x00000020
.set KB_EFER_MSR,       0xC0000080
.set KB_EFER_LME,       0x00000100

/* @kb-single-header-debug-begin */
#if KB_CONFIG_DEBUG
.macro KB_EARLY_PUTCHAR ch
    movw $0x3F8, %dx
    movb $\ch, %al
    outb %al, %dx
.endm
#else
.macro KB_EARLY_PUTCHAR ch
.endm
#endif
/* @kb-single-header-debug-end */

.section .text.boot, "ax", @progbits
.code32

.balign 4
.globl kb_x86_64_multiboot_header
kb_x86_64_multiboot_header:
    .long KB_MB_MAGIC
    .long KB_MB_FLAGS
    .long KB_MB_CHECKSUM
    .long __kb_pa_multiboot_header
    .long __kb_pa_image_start
    .long __kb_pa_image_end
    .long __kb_pa_bss_end
    .long __kb_pa_entry

.globl _start
.type _start, @function
_start:
    cli

    /* 32 位阶段仍以物理地址访问数据和代码。 */
    movl %eax, __kb_pa_saved_magic
    movl %ebx, __kb_pa_saved_info

    leal __kb_pa_boot_gdtr32, %eax
    lgdt (%eax)
    movw $0x18, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $(__kb_pa_boot_stack_top), %esp

    /* 最早期的串口心跳：不依赖任何虚拟地址。 */
    KB_EARLY_PUTCHAR 'K'

    /*
     * 可选的高地址直接映射：把物理 0..1 GiB 映射到
     * [KB_VMA_OFFSET, KB_VMA_OFFSET + 1 GiB)。
     *
     * 链接器要求 KB_VMA_OFFSET 2 MiB 对齐；当它不按 1 GiB 对齐时，
     * 映射会跨两个 1 GiB 虚拟窗口，因此这里准备两个 PD。
     * 无论是否使用高地址，低地址恒等映射都保留给早期启动和固件数据。
     */
    movl $__kb_vma_enabled, %eax
    testl %eax, %eax
    jz .Lboot_no_high_map

    /* PML4[high_pml4_index] = pdpt_high | present|rw */
    movl $__kb_high_pml4_index, %eax
    movl $(__kb_pa_boot_pml4), %ebx
    leal (%ebx,%eax,8), %ebx
    movl $(__kb_pa_boot_pdpt_high), %edx
    orl $3, %edx
    movl %edx, (%ebx)
    movl $0, 4(%ebx)

    /* pdpt_high[high_pdpt_index] = pd_high0 | present|rw */
    movl $__kb_high_pdpt_index, %eax
    movl $(__kb_pa_boot_pdpt_high), %ebx
    leal (%ebx,%eax,8), %ebx
    movl $(__kb_pa_boot_pd_high0), %edx
    orl $3, %edx
    movl %edx, (%ebx)
    movl $0, 4(%ebx)

    /* 如果窗口起点不在 1 GiB 边界，还需要下一个 1 GiB 段的 PD。 */
    movl $__kb_high_start_pd, %edi
    testl %edi, %edi
    jz .Lboot_high_no_second_pd
    movl $__kb_high_pdpt_index, %eax
    incl %eax
    movl $(__kb_pa_boot_pdpt_high), %ebx
    leal (%ebx,%eax,8), %ebx
    movl $(__kb_pa_boot_pd_high1), %edx
    orl $3, %edx
    movl %edx, (%ebx)
    movl $0, 4(%ebx)
.Lboot_high_no_second_pd:

    /*
     * 填 PD_high0：从 high_start_pd 项开始映射物理 0、2 MiB、...
     * 填完后 EAX = 0..1 GiB 中落在第一个虚拟 1 GiB 段里的页数。
     */
    movl $(__kb_pa_boot_pd_high0), %ebx
    movl $__kb_high_start_pd, %ecx
    xorl %eax, %eax
.Lboot_high_fill0:
    cmpl $512, %ecx
    jae .Lboot_high_fill0_done
    movl %eax, %edx
    shll $21, %edx
    orl $0x83, %edx
    movl %edx, (%ebx,%ecx,8)
    movl $0, 4(%ebx,%ecx,8)
    incl %eax
    incl %ecx
    jmp .Lboot_high_fill0
.Lboot_high_fill0_done:

    /* 填 PD_high1：剩余物理页，映射到下一个 1 GiB 虚拟窗口。 */
    movl $__kb_high_start_pd, %edi
    testl %edi, %edi
    jz .Lboot_high_done
    movl $(__kb_pa_boot_pd_high1), %ebx
    xorl %ecx, %ecx
    movl %eax, %edx
.Lboot_high_fill1:
    cmpl %edi, %ecx
    jae .Lboot_high_done
    movl %edx, %esi
    shll $21, %esi
    orl $0x83, %esi
    movl %esi, (%ebx,%ecx,8)
    movl $0, 4(%ebx,%ecx,8)
    incl %edx
    incl %ecx
    jmp .Lboot_high_fill1
.Lboot_high_done:
.Lboot_no_high_map:

    movl %cr4, %eax
    orl $KB_CR4_PAE, %eax
    movl %eax, %cr4

    movl $(__kb_pa_boot_pml4), %eax
    movl %eax, %cr3

    movl $KB_EFER_MSR, %ecx
    rdmsr
    orl $KB_EFER_LME, %eax
    wrmsr

    movl %cr0, %eax
    orl $(KB_CR0_PE | KB_CR0_MP | KB_CR0_NE | KB_CR0_PG), %eax
    andl $~(KB_CR0_EM | KB_CR0_TS | KB_CR0_CD | KB_CR0_NW), %eax
    movl %eax, %cr0

    /* 先进入物理地址下的 64 位代码，再从那里跳到链接 VMA。 */
    ljmp $0x10, $(__kb_pa_boot64_phys)

.code64
.globl boot64_phys
boot64_phys:
    movabsq $boot64_high, %rax
    jmp *%rax

boot64_high:
    movw $0x18, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    lgdt kb_x86_64_boot_gdtr64(%rip)

    lea kb_x86_64_boot_stack_top(%rip), %rsp
    cld
    lea __bss_start(%rip), %rdi
    lea __bss_end(%rip), %rcx
    subq %rdi, %rcx
    shrq $3, %rcx
    xorl %eax, %eax
    rep stosq

    lea kb_x86_64_boot_stack_top(%rip), %rsp
    xorl %ebp, %ebp

    /* 第二阶段心跳：已经进入 64 位长模式和链接 VMA。 */
    KB_EARLY_PUTCHAR 'L'

    movl kb_x86_64_saved_magic(%rip), %edi
    movl kb_x86_64_saved_info(%rip), %esi
    call kb_x86_64_bootstrap

.Lhang:
    cli
    hlt
    jmp .Lhang

.section .data.boot, "aw", @progbits

.balign 4
.globl kb_x86_64_saved_magic
kb_x86_64_saved_magic:
    .long 0
.globl kb_x86_64_saved_info
kb_x86_64_saved_info:
    .long 0

.balign 16
.globl kb_x86_64_boot_gdt
kb_x86_64_boot_gdt:
    .quad 0x0000000000000000
    .quad 0x00cf9b000000ffff   /* 0x08: 32-bit kernel code */
    .quad 0x00af9b000000ffff   /* 0x10: 64-bit kernel code */
    .quad 0x00cf93000000ffff   /* 0x18: data */
    .quad 0x00affb000000ffff   /* 0x20: 64-bit user code -> 0x23 */
    .quad 0x00cff3000000ffff   /* 0x28: user data -> 0x2b */
    .quad 0                    /* 0x30: TSS descriptor low (payload fills) */
    .quad 0                    /* 0x38: TSS descriptor high */
kb_x86_64_boot_gdt_end:

.globl kb_x86_64_boot_gdtr32
kb_x86_64_boot_gdtr32:
    .word kb_x86_64_boot_gdt_end - kb_x86_64_boot_gdt - 1
    .long __kb_pa_boot_gdt

.balign 8
.globl kb_x86_64_boot_gdtr64
kb_x86_64_boot_gdtr64:
    .word kb_x86_64_boot_gdt_end - kb_x86_64_boot_gdt - 1
    .quad kb_x86_64_boot_gdt

/*
 * 初始页表：
 *   PML4[0] -> PDPT[0] -> PD0：0..1 GiB 恒等映射（2 MiB WB）。
 *   PML4[0] -> PDPT[3] -> PD3：LAPIC/IOAPIC 两个 2 MiB 窗口，uncached。
 *   PML4[hi] -> PDPT_high -> PD_high0/1：高地址直接映射（可选）。
 *
 * 高低两个视图都只覆盖物理 0..1 GiB；1 GiB 以上的 RAM 尚未映射。
 */
.balign 4096
.globl kb_x86_64_boot_pml4
kb_x86_64_boot_pml4:
    .quad __kb_pa_boot_pdpt + 0x3
    .zero 8 * 511

.balign 4096
.globl kb_x86_64_boot_pdpt
kb_x86_64_boot_pdpt:
    .quad __kb_pa_boot_pd0 + 0x3
    .quad 0
    .quad 0
    .quad __kb_pa_boot_pd3 + 0x3
    .zero 8 * 508

.balign 4096
.globl kb_x86_64_boot_pd0
kb_x86_64_boot_pd0:
.set kb_page_index, 0
.rept 512
    .quad (kb_page_index * 0x200000) | 0x83
    .set kb_page_index, kb_page_index + 1
.endr

.balign 4096
.globl kb_x86_64_boot_pd3
kb_x86_64_boot_pd3:
    .zero 8 * 502
    .quad 0xFEC00000 | 0x9B
    .quad 0xFEE00000 | 0x9B
    .zero 8 * 8

.balign 4096
.globl kb_x86_64_boot_pdpt_high
kb_x86_64_boot_pdpt_high:
    .zero 8 * 512

.balign 4096
.globl kb_x86_64_boot_pd_high0
kb_x86_64_boot_pd_high0:
    .zero 8 * 512

.balign 4096
.globl kb_x86_64_boot_pd_high1
kb_x86_64_boot_pd_high1:
    .zero 8 * 512

.section .bss, "aw", @nobits
.balign 16
.globl kb_x86_64_boot_stack_bottom
.globl kb_x86_64_boot_stack_top
kb_x86_64_boot_stack_bottom:
    .space 16384
kb_x86_64_boot_stack_top:

.section .note.GNU-stack, "", @progbits
