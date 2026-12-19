/*
 * kb RISC-V 64 最小 S-mode trap 入口。
 *
 * 只用于 kb 阶段：保存必要状态后转到 C 侧 fatal 处理并停机。payload
 * 接管后应安装自己的 stvec/trap 处理。入口 4 字节对齐，使用 direct mode。
 */

.option push
.option norelax

.section .text.boot, "ax", @progbits
.balign 4
.globl kb_riscv64_trap_entry
kb_riscv64_trap_entry:
    addi sp, sp, -16
    csrr a0, scause
    csrr a1, sepc
    csrr a2, stval
    call kb_riscv64_fatal_exception
.Ltrap_hang:
    wfi
    j .Ltrap_hang

.option pop

.section .note.GNU-stack, "", @progbits
