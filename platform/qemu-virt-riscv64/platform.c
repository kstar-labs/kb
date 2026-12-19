/*
 * QEMU virt / RISC-V 64 平台 profile。
 *
 * QEMU virt（默认 OpenSBI）布局：RAM 从 0x80000000 开始，OpenSBI 保留前
 * 2 MiB，第二阶段入口在 0x80200000；NS16550A 调试串口在 0x10000000。
 * kb 运行时不解析 DTS，本 profile 由开发者/AI 阅读 DTS 后静态填写。
 */

#include "kb/config.h"

#if defined(__riscv) && __riscv_xlen == 64 && \
    KB_CONFIG_PLATFORM == KB_PLATFORM_QEMU_VIRT_RISCV64

#include "kb/kb.h"
#include "kb/riscv64.h"
#include "../common/platform.h"

#if KB_CONFIG_PLATFORM_RAM_SIZE <= 0x200000
#error "QEMU virt RV64 RAM size must be larger than the 2 MiB OpenSBI area"
#endif

#define KB_QEMU_RV64_OPENSBI_BASE KB_CONFIG_PLATFORM_RAM_BASE
#define KB_QEMU_RV64_OPENSBI_SIZE 0x00200000ULL

static const struct kb_memory_region g_qemu_rv64_memory_regions[] = {
    {
        KB_QEMU_RV64_OPENSBI_BASE,
        KB_QEMU_RV64_OPENSBI_SIZE,
        KB_MEMORY_RESERVED,
        KB_MEMORY_FLAG_NONE
    },
    {
        KB_CONFIG_PLATFORM_RAM_BASE + KB_QEMU_RV64_OPENSBI_SIZE,
        KB_CONFIG_PLATFORM_RAM_SIZE - KB_QEMU_RV64_OPENSBI_SIZE,
        KB_MEMORY_USABLE,
        KB_MEMORY_FLAG_NONE
    }
};

static const struct kb_platform_desc g_qemu_rv64_platform = {
    .name = "qemu-virt",
    .bootloader_name = NULL,
    .cmdline = NULL,
    .cpu_count = KB_CONFIG_CPU_COUNT,
    .cpu_hw_base = 0ULL,
    .cpu_hw_stride = 1ULL,
    .normal_regions = {
        { KB_CONFIG_PLATFORM_RAM_BASE, KB_CONFIG_PLATFORM_RAM_SIZE }
    },
    .normal_region_count = 1U,
    .device_regions = {
        { 0ULL, KB_CONFIG_PLATFORM_RAM_BASE }
    },
    .device_region_count = 1U,
    .memory_regions = g_qemu_rv64_memory_regions,
    .memory_region_count =
        (uint32_t)(sizeof(g_qemu_rv64_memory_regions) /
                   sizeof(g_qemu_rv64_memory_regions[0])),
    .console_kind = KB_PLATFORM_CONSOLE_8250,
    .console_base = KB_CONFIG_RISCV64_DEBUG_UART_BASE,
    .console_reg_shift = 0U,
    .psci_policy = KB_PLATFORM_PSCI_NONE,
    .power_kind = KB_PLATFORM_POWER_SBI,
    .flags = 0ULL
};

const struct kb_platform_desc *kb_platform_desc(void)
{
    return &g_qemu_rv64_platform;
}

#endif /* __riscv */
