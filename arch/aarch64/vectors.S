/*
 * kb AArch64 异常向量。
 *
 * EL1 向量在 handoff 前由 kb 安装，所有异常进入 fatal 路径；payload
 * 接管后可以替换 VBAR_EL1。EL2 向量只在 EL2->EL1 的 PSCI proxy 模式
 * 安装；Lower EL AArch64 的同步异常槽位处理 SMC trap，把 PSCI 调用
 * 转发给 QEMU，其余异常进入 fatal 路径。
 */

.macro KB_VECTOR target
    .balign 0x80
    b \target
.endm

.section .text.boot, "ax", @progbits
.balign 0x800
.globl kb_aarch64_el1_vectors
kb_aarch64_el1_vectors:
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal

    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal

    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal

    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal
    KB_VECTOR kb_aarch64_el1_fatal

kb_aarch64_el1_fatal:
    bl kb_aarch64_fatal_exception
.Lel1_fatal_hang:
    wfe
    b .Lel1_fatal_hang

.balign 0x800
.globl kb_aarch64_el2_vectors
kb_aarch64_el2_vectors:
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal

    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal

    KB_VECTOR kb_aarch64_el2_sync
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal

    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal
    KB_VECTOR kb_aarch64_el2_fatal

kb_aarch64_el2_sync:
    mrs x16, esr_el2
    lsr x17, x16, #26
    cmp x17, #0x17 /* SMC from a lower EL */
    b.ne kb_aarch64_el2_fatal

    /* 直接向 QEMU PSCI conduit 转发；x0..x3 原样透传和返回。 */
    smc #0

    mrs x16, elr_el2
    add x16, x16, #4
    msr elr_el2, x16
    isb
    eret

kb_aarch64_el2_fatal:
    bl kb_aarch64_fatal_exception
.Lel2_fatal_hang:
    wfe
    b .Lel2_fatal_hang

.section .note.GNU-stack, "", @progbits
