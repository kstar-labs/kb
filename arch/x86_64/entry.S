/*
 * kb x86_64 Multiboot1 引导入口。
 *
 * QEMU 以 32 位保护模式进入 _start，magic 在 EAX、Multiboot info 物理
 * 地址在 EBX。这里建立最小 GDT 和恒等页表，进入长模式，清零 BSS，然后
 * 交给 C 侧 kb_x86_64_bootstrap()，由它构造 boot info 并调用 payload。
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
kb_x86_64_multiboot_header:
    .long KB_MB_MAGIC
    .long KB_MB_FLAGS
    .long KB_MB_CHECKSUM
    .long kb_x86_64_multiboot_header
    .long _skernel
    .long _edata
    .long _ebss
    .long _start

.globl _start
.type _start, @function
_start:
    cli
    movl %eax, kb_x86_64_saved_magic
    movl %ebx, kb_x86_64_saved_info

    lgdt kb_x86_64_boot_gdtr32
    movw $0x18, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $kb_x86_64_boot_stack_top, %esp

    /* 最早期的串口心跳：只依赖 32 位 I/O 和已经可用的 COM1。 */
    KB_EARLY_PUTCHAR 'K'

    movl %cr4, %eax
    orl $KB_CR4_PAE, %eax
    movl %eax, %cr4

    movl $kb_x86_64_boot_pml4, %eax
    movl %eax, %cr3

    movl $KB_EFER_MSR, %ecx
    rdmsr
    orl $KB_EFER_LME, %eax
    wrmsr

    movl %cr0, %eax
    orl $(KB_CR0_PE | KB_CR0_MP | KB_CR0_NE | KB_CR0_PG), %eax
    andl $~(KB_CR0_EM | KB_CR0_TS | KB_CR0_CD | KB_CR0_NW), %eax
    movl %eax, %cr0

    ljmp $0x10, $boot64_entry

.code64
boot64_entry:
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

    /* 第二阶段心跳：已经进入 64 位长模式和恒等地址空间。 */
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
kb_x86_64_saved_magic:
    .long 0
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

kb_x86_64_boot_gdtr32:
    .word kb_x86_64_boot_gdt_end - kb_x86_64_boot_gdt - 1
    .long kb_x86_64_boot_gdt

.balign 8
.globl kb_x86_64_boot_gdtr64
kb_x86_64_boot_gdtr64:
    .word kb_x86_64_boot_gdt_end - kb_x86_64_boot_gdt - 1
    .quad kb_x86_64_boot_gdt

/*
 * 初始页表：
 *   PML4[0] -> PDPT[0] -> PD0：0..1 GiB 恒等映射（2 MiB WB）。
 *   PML4[0] -> PDPT[3] -> PD3：LAPIC/IOAPIC 两个 2 MiB 窗口，uncached。
 *
 * 目前的 QEMU x86_64 原型运行在 256 MiB；1 GiB 以上的 RAM 不在启动映射内。
 */
.balign 4096
.globl kb_x86_64_boot_pml4
kb_x86_64_boot_pml4:
    .quad kb_x86_64_boot_pdpt + 0x3
    .zero 8 * 511

.balign 4096
kb_x86_64_boot_pdpt:
    .quad kb_x86_64_boot_pd0 + 0x3
    .quad 0
    .quad 0
    .quad kb_x86_64_boot_pd3 + 0x3
    .zero 8 * 508

.balign 4096
kb_x86_64_boot_pd0:
.set kb_page_index, 0
.rept 512
    .quad (kb_page_index * 0x200000) | 0x83
    .set kb_page_index, kb_page_index + 1
.endr

.balign 4096
kb_x86_64_boot_pd3:
    .zero 8 * 502
    .quad 0xFEC00000 | 0x9B
    .quad 0xFEE00000 | 0x9B
    .zero 8 * 8

.section .bss, "aw", @nobits
.balign 16
.globl kb_x86_64_boot_stack_bottom
.globl kb_x86_64_boot_stack_top
kb_x86_64_boot_stack_bottom:
    .space 16384
kb_x86_64_boot_stack_top:

.section .note.GNU-stack, "", @progbits
