#ifndef KB_AARCH64_H
#define KB_AARCH64_H

#include "ktypes.h"

/*
 * AArch64 启动环境的 PSCI 调用方式。
 *
 * psci_method 为 KB_AARCH64_PSCI_NONE 时，kb 不会尝试 HVC/SMC；
 * kb_cpu_start() 返回 KB_ERR_UNSUPPORTED，关机/复位退化为 wfe 循环。
 */
enum kb_aarch64_psci_method {
    KB_AARCH64_PSCI_NONE = 0,
    KB_AARCH64_PSCI_HVC = 1,
    KB_AARCH64_PSCI_SMC = 2
};

/*
 * AArch64 架构私有状态，boot info 的 arch_state 指向该结构。
 *
 * boot_el:    初始启动 EL（QEMU virt 默认 1，virtualization=on 时为 2）
 * current_el: kb 建立环境后的 EL；EL2->EL1 下降后为 1，VHE 模式保持 2
 * vhe_enabled: 是否实际进入 VHE 模式
 * psci_proxy:  EL2->EL1 模式下是否安装了 SMC->EL2 的 PSCI proxy
 *
 * ttbr0_pa/ttbr1_pa 是物理地址；ttbr1_pa 在低地址模式下为 0。
 * vector_base 和 boot_stack_top 是 payload 地址空间中的 VMA。
 */
struct kb_aarch64_boot_state {
    uint32_t boot_el;
    uint32_t current_el;
    uint32_t psci_method;
    uint32_t vhe_enabled;
    uint32_t psci_proxy;

    uint64_t load_base;
    uint64_t vma_offset;

    uint64_t ttbr0_pa;
    uint64_t ttbr1_pa;
    uint64_t vector_base;
    uint64_t boot_stack_top;

    uint64_t fdt_pa;
};

#endif /* KB_AARCH64_H */
