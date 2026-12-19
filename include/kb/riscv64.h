#ifndef KB_RISCV64_H
#define KB_RISCV64_H

#include "ktypes.h"

/*
 * RISC-V 64 架构私有状态，boot info 的 arch_state 指向该结构。
 *
 * boot_hartid 是入口 a0 保存的启动 hartid；sbi_* 字段记录 OpenSBI/其他
 * SBI 固件的能力探测结果。page_table_root_pa 是 satp 使用的物理根表，
 * trap_base/boot_stack_top 是 payload 地址空间中的 VMA。
 */
struct kb_riscv64_boot_state {
    uint64_t boot_hartid;
    uint32_t sbi_spec_version;
    uint32_t sbi_hsm_available;
    uint32_t sbi_srst_available;
    uint32_t reserved;

    uint64_t load_base;
    uint64_t vma_offset;
    uint64_t page_table_root_pa;
    uint64_t trap_base;
    uint64_t boot_stack_top;
    uint64_t fdt_pa;
};

#endif /* KB_RISCV64_H */
