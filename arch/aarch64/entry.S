/*
 * kb AArch64 启动入口。
 *
 * QEMU 以 raw ARM64 Image 加载，x0 = DTB 物理地址，初始 EL 由 QEMU
 * 机器配置决定（EL1 或 EL2）。镜像头位于物理镜像开头，code0 是到
 * kb_aarch64_entry 的相对分支；所有启动前代码通过 __kb_pa_* 物理别名
 * 访问数据，MMU 切换后跳到链接 VMA 的 continuation。
 *
 * 寄存器约定：
 *   BSP: x0 = DTB PA
 *   AP : x0 = mailbox PA（PSCI CPU_ON 的 context_id）
 */

.set KB_AARCH64_STACK_SIZE, 16384
.set KB_AARCH64_EL2_STACK_SIZE, 16384

.set KB_AARCH64_SETUP_DESCEND, 1
.set KB_AARCH64_SETUP_FAIL, 2

.section .text.boot.entry, "ax", @progbits
.balign 4
.globl kb_aarch64_image_header
kb_aarch64_image_header:
    b kb_aarch64_entry
    .word 0
    .quad KB_LOAD_BASE - 0x40000000
    .quad __kb_image_size
    .quad 0x0000000000000002 /* little-endian, 4 KiB granule */
    .quad 0
    .quad 0
    .quad 0
    .ascii "ARMd"
    .word 0

.globl _start
.globl kb_aarch64_entry
_start:
kb_aarch64_entry:
    msr daifset, #0xf

    /* 保存 QEMU 传入的 DTB 物理地址；.data.boot 不会被 BSS 清零。 */
    ldr x1, =__kb_pa_saved_dtb
    str x0, [x1]

    msr spsel, #1

    /* 先按 CurrentEL 选择物理栈，清零 BSS。 */
    mrs x2, CurrentEL
    lsr x2, x2, #2
    and x2, x2, #3
    cmp x2, #2
    b.ne .Lbsp_bss_use_boot_stack
    ldr x0, =__kb_pa_el2_stacks
    add x0, x0, #KB_AARCH64_EL2_STACK_SIZE
    b .Lbsp_bss_set_sp
.Lbsp_bss_use_boot_stack:
    ldr x0, =__kb_pa_boot_stacks
    add x0, x0, #KB_AARCH64_STACK_SIZE
.Lbsp_bss_set_sp:
    mov sp, x0

    ldr x0, =__kb_pa_bss_start
    ldr x1, =__kb_pa_bss_end
    mov x2, #0
.Lbsp_clear_bss:
    cmp x0, x1
    b.hs .Lbsp_clear_bss_done
    str x2, [x0], #8
    b .Lbsp_clear_bss
.Lbsp_clear_bss_done:

    /* BSS 包含栈本身，清零后重新选择启动栈。 */
    mrs x2, CurrentEL
    lsr x2, x2, #2
    and x2, x2, #3
    cmp x2, #2
    b.ne .Lbsp_use_boot_stack
    ldr x0, =__kb_pa_el2_stacks
    add x0, x0, #KB_AARCH64_EL2_STACK_SIZE
    b .Lbsp_set_sp
.Lbsp_use_boot_stack:
    ldr x0, =__kb_pa_boot_stacks
    add x0, x0, #KB_AARCH64_STACK_SIZE
.Lbsp_set_sp:
    mov sp, x0

    mov x0, #0 /* is_ap */
    mov x1, #0 /* cpu_id */
    bl kb_aarch64_cpu_setup

    cmp x0, #KB_AARCH64_SETUP_DESCEND
    b.eq .Lbsp_eret
    cmp x0, #KB_AARCH64_SETUP_FAIL
    b.eq .Lbsp_fail
    b kb_aarch64_boot_common

.Lbsp_eret:
    eret
.Lbsp_fail:
    wfe
    b .Lbsp_fail

.globl kb_aarch64_el1_entry
kb_aarch64_el1_entry:
    b kb_aarch64_boot_common

.globl kb_aarch64_boot_common
kb_aarch64_boot_common:
    ldr x0, =__kb_vma_offset
    bl kb_aarch64_mmu_init_primary
    ldr x0, =kb_aarch64_bsp_high
    br x0

.globl kb_aarch64_bsp_high
kb_aarch64_bsp_high:
    ldr x0, =kb_aarch64_boot_stacks
    add x0, x0, #KB_AARCH64_STACK_SIZE
    mov sp, x0

    ldr x0, =kb_aarch64_el1_vectors
    msr vbar_el1, x0
    isb

    bl kb_aarch64_bootstrap

.Lbsp_hang:
    wfe
    b .Lbsp_hang

.globl kb_aarch64_ap_entry
kb_aarch64_ap_entry:
    msr daifset, #0xf
    msr spsel, #1

    /* x19 保存 mailbox 物理地址，跨 EL 切换和 C 调用保持。 */
    mov x19, x0
    ldr w1, [x19, #8] /* mailbox.cpu_id */

    mrs x2, CurrentEL
    lsr x2, x2, #2
    and x2, x2, #3

    cmp x2, #2
    b.ne .Lap_use_boot_stack
    ldr x0, =__kb_pa_el2_stacks
    b .Lap_stack_base
.Lap_use_boot_stack:
    ldr x0, =__kb_pa_boot_stacks
.Lap_stack_base:
    add x3, x1, #1
    lsl x3, x3, #14 /* (cpu_id + 1) * 16 KiB */
    add x0, x0, x3
    mov sp, x0

    mov x0, #1 /* is_ap */
    bl kb_aarch64_cpu_setup

    cmp x0, #KB_AARCH64_SETUP_DESCEND
    b.eq .Lap_eret
    cmp x0, #KB_AARCH64_SETUP_FAIL
    b.eq .Lap_fail
    b kb_aarch64_ap_common

.Lap_eret:
    eret
.Lap_fail:
    wfe
    b .Lap_fail

.globl kb_aarch64_ap_el1_entry
kb_aarch64_ap_el1_entry:
    b kb_aarch64_ap_common

.globl kb_aarch64_ap_common
kb_aarch64_ap_common:
    ldr x0, =__kb_vma_offset
    bl kb_aarch64_mmu_enable_existing
    ldr x0, =kb_aarch64_ap_high
    br x0

.globl kb_aarch64_ap_high
kb_aarch64_ap_high:
    ldr x0, [x19, #0] /* mailbox.stack_top (VMA) */
    mov sp, x0

    ldr x0, =kb_aarch64_el1_vectors
    msr vbar_el1, x0
    isb

    ldr w0, [x19, #8]
    ldr x1, [x19, #16]
    ldr x2, [x19, #24]
    bl kb_aarch64_ap_main

.Lap_hang:
    wfe
    b .Lap_hang

.section .data.boot, "aw", @progbits
.balign 8
.globl kb_aarch64_saved_dtb
kb_aarch64_saved_dtb:
    .quad 0

.section .note.GNU-stack, "", @progbits
