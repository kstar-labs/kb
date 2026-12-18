/*
 * kb x86_64 AP 低地址 trampoline。
 *
 * 这个二进制块被复制到 KB_X86_64_AP_TRAMPOLINE_PHYS，由 SIPI 以实模式
 * CS:IP = (vector << 8):0 进入。它建立临时 GDT、进入长模式、加载 kb 的
 * 初始 PML4/GDT，切换到 mailbox 中的 AP 栈，然后调用 kb 的 AP 入口。
 */

/* 低地址 AP trampoline 的固定物理布局；与 kb.h/internal.h 中的 C 常量保持一致。 */
.set KB_X86_64_AP_TRAMPOLINE_PHYS, 0x00007000
.set KB_X86_64_AP_MAILBOX_PHYS, 0x00007F00
.set KB_X86_64_AP_MAILBOX_STACK_TOP_OFF, 0
.set KB_X86_64_AP_MAILBOX_CPU_ID_OFF, 8
.set KB_X86_64_AP_MAILBOX_ENTRY_OFF, 16
.set KB_X86_64_AP_MAILBOX_ARG_OFF, 24


.set KB_CR0_PE,    0x00000001
.set KB_CR0_MP,    0x00000002
.set KB_CR0_EM,    0x00000004
.set KB_CR0_TS,    0x00000008
.set KB_CR0_NE,    0x00000020
.set KB_CR0_NW,    0x20000000
.set KB_CR0_CD,    0x40000000
.set KB_CR0_PG,    0x80000000
.set KB_CR4_PAE,   0x00000020
.set KB_EFER_MSR,  0xC0000080
.set KB_EFER_LME,  0x00000100

.extern kb_x86_64_boot_pml4
.extern kb_x86_64_boot_gdtr64
.extern kb_x86_64_ap_boot

.section .text.ap_tramp, "ax", @progbits
.code16
.balign 16
.globl kb_x86_64_ap_trampoline_start
kb_x86_64_ap_trampoline_start:
    cli
    cld
    xorw %ax, %ax
    movw %ax, %ss
    movw $0x7F00, %sp

    movw %cs, %ax
    movw %ax, %ds
    movw %ax, %es

    lgdtl kb_ap_gdt_desc - kb_x86_64_ap_trampoline_start

    movl %cr0, %eax
    orl $KB_CR0_PE, %eax
    movl %eax, %cr0

    ljmpl $0x08, $(KB_X86_64_AP_TRAMPOLINE_PHYS + (kb_ap_pm32 - kb_x86_64_ap_trampoline_start))

.code32
kb_ap_pm32:
    movw $0x18, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    movl %cr0, %eax
    andl $~(KB_CR0_EM | KB_CR0_TS | KB_CR0_CD | KB_CR0_NW), %eax
    orl $(KB_CR0_MP | KB_CR0_NE), %eax
    movl %eax, %cr0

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
    orl $KB_CR0_PG, %eax
    movl %eax, %cr0

    ljmpl $0x10, $(KB_X86_64_AP_TRAMPOLINE_PHYS + (kb_ap_long64 - kb_x86_64_ap_trampoline_start))

.code64
kb_ap_long64:
    movw $0x18, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    movabsq $kb_x86_64_boot_gdtr64, %rax
    lgdt (%rax)

    movw $0x18, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    movabsq $KB_X86_64_AP_MAILBOX_PHYS, %rbx
    movq KB_X86_64_AP_MAILBOX_STACK_TOP_OFF(%rbx), %rsp
    movl KB_X86_64_AP_MAILBOX_CPU_ID_OFF(%rbx), %edi
    movq KB_X86_64_AP_MAILBOX_ENTRY_OFF(%rbx), %rsi
    movq KB_X86_64_AP_MAILBOX_ARG_OFF(%rbx), %rdx

    xorl %ebp, %ebp
    movabsq $kb_x86_64_ap_boot, %rax
    call *%rax

1:
    cli
    hlt
    jmp 1b

.balign 8
kb_ap_gdt:
    .quad 0x0000000000000000
    .quad 0x00cf9b000000ffff /* 0x08: 32-bit code */
    .quad 0x00af9b000000ffff /* 0x10: 64-bit code */
    .quad 0x00cf93000000ffff /* 0x18: data */
kb_ap_gdt_end:

kb_ap_gdt_desc:
    .word kb_ap_gdt_end - kb_ap_gdt - 1
    .long KB_X86_64_AP_TRAMPOLINE_PHYS + (kb_ap_gdt - kb_x86_64_ap_trampoline_start)

.globl kb_x86_64_ap_trampoline_end
kb_x86_64_ap_trampoline_end:

.section .note.GNU-stack, "", @progbits
