/*
 * kb RISC-V 64 启动入口（OpenSBI S-mode 之后）。
 *
 * 入口约定：a0 = boot hartid，a1 = DTB 物理地址。
 * 启动阶段在物理地址运行；MMU 打开后跳到链接 VMA 的 continuation。
 * 分页前通过 PC 相对寻址访问镜像内符号，绝对物理/链接地址使用本文件
 * 末尾的 literal pool 装载，避免 medany 无法直接表示高低地址差的问题。
 */

.equ KB_RISCV64_STACK_SIZE, 16384

.section .text.boot.entry, "ax", @progbits
.option push
.option norelax

.balign 4
.globl _start
.globl kb_riscv64_entry
_start:
kb_riscv64_entry:
    fence.i

    /* 保存 OpenSBI 传入的 boot hartid 和 DTB 物理地址。 */
    lla t0, kb_riscv64_saved_hartid
    sd a0, 0(t0)
    lla t0, kb_riscv64_saved_dtb
    sd a1, 0(t0)

    csrw sie, zero
    csrw sip, zero

    /* MMU 打开前使用物理 GP 别名。 */
    lla t0, .Lgp_phys
    ld gp, 0(t0)

    /* 安装早期 trap 向量（物理地址）。 */
    lla t0, kb_riscv64_trap_entry
    csrw stvec, t0
    fence.i

    /* 使用物理启动栈，然后清零 BSS。 */
    lla t0, kb_riscv64_boot_stacks
    li t1, KB_RISCV64_STACK_SIZE
    add t0, t0, t1
    mv sp, t0

    lla t0, __bss_start
    lla t1, __bss_end
.Lbsp_clear_bss:
    bgeu t0, t1, .Lbsp_clear_bss_done
    sd zero, 0(t0)
    addi t0, t0, 8
    j .Lbsp_clear_bss
.Lbsp_clear_bss_done:

    /* BSS 包含栈本身，清零后重新设置物理栈。 */
    lla t0, kb_riscv64_boot_stacks
    li t1, KB_RISCV64_STACK_SIZE
    add t0, t0, t1
    mv sp, t0

    /* 建立 Sv39 初始页表并打开 MMU。 */
    lla t0, .Lvma_offset
    ld a0, 0(t0)
    call kb_riscv64_mmu_init_primary
    fence.i

    /* 跳到链接 VMA 的 continuation。 */
    lla t0, .Lbsp_high_ptr
    ld t0, 0(t0)
    jr t0

.globl kb_riscv64_bsp_high
kb_riscv64_bsp_high:
    lla t0, .Lgp_high
    ld gp, 0(t0)

    lla t0, kb_riscv64_boot_stacks
    li t1, KB_RISCV64_STACK_SIZE
    add t0, t0, t1
    mv sp, t0

    lla t0, kb_riscv64_trap_entry
    csrw stvec, t0
    fence.i

    call kb_riscv64_bootstrap

.Lbsp_hang:
    wfi
    j .Lbsp_hang

/*
 * AP 入口由 SBI HSM 以物理地址进入：
 *   a0 = hartid，a1 = mailbox 物理地址（opaque）。
 * x19/s1 保存 mailbox PA，跨 MMU 切换和 C 调用保持。
 */
.globl kb_riscv64_ap_entry
kb_riscv64_ap_entry:
    fence.i
    mv s0, a0
    mv s1, a1

    csrw sie, zero
    csrw sip, zero

    lla t0, .Lgp_phys
    ld gp, 0(t0)

    lla t0, kb_riscv64_trap_entry
    csrw stvec, t0
    fence.i

    /* 读取 mailbox.cpu_id，选择该 CPU 的早期物理栈。 */
    lw t1, 8(s1)
    lla t0, kb_riscv64_boot_stacks
    addi t2, t1, 1
    li t3, KB_RISCV64_STACK_SIZE
    mul t2, t2, t3
    add t0, t0, t2
    mv sp, t0

    /* 复用 BSP 的页表 root，只写 satp/刷新 TLB。 */
    lla t0, .Lvma_offset
    ld a0, 0(t0)
    call kb_riscv64_mmu_enable_existing
    fence.i

    lla t0, .Lap_high_ptr
    ld t0, 0(t0)
    jr t0

.globl kb_riscv64_ap_high
kb_riscv64_ap_high:
    lla t0, .Lgp_high
    ld gp, 0(t0)

    ld t0, 0(s1) /* mailbox.stack_top (VMA) */
    mv sp, t0

    lla t0, kb_riscv64_trap_entry
    csrw stvec, t0
    fence.i

    lw a0, 8(s1)
    ld a1, 16(s1)
    ld a2, 24(s1)
    call kb_riscv64_ap_main

.Lap_hang:
    wfi
    j .Lap_hang

/* 给 C 返回 AP 入口物理地址；绝对物理地址从 literal pool 装载。 */
.globl kb_riscv64_ap_entry_pa
kb_riscv64_ap_entry_pa:
    lla t0, .Lap_entry_pa
    ld a0, 0(t0)
    ret

.balign 8
.Lgp_phys:
    .dword __kb_pa_global_pointer
.Lgp_high:
    .dword __global_pointer$
.Lvma_offset:
    .dword KB_VMA_OFFSET
.Lbsp_high_ptr:
    .dword kb_riscv64_bsp_high
.Lap_high_ptr:
    .dword kb_riscv64_ap_high
.Lap_entry_pa:
    .dword __kb_pa_ap_entry

.option pop

.section .data.boot, "aw", @progbits
.balign 8
.globl kb_riscv64_saved_hartid
kb_riscv64_saved_hartid:
    .dword 0
.globl kb_riscv64_saved_dtb
kb_riscv64_saved_dtb:
    .dword 0
.globl kb_riscv64_vma_offset_value
kb_riscv64_vma_offset_value:
    .dword KB_VMA_OFFSET

.section .note.GNU-stack, "", @progbits
