/*
 * QEMU virt / AArch64 平台 profile。
 *
 * 这些值对应 QEMU virt 的默认设备树：RAM 从 0x40000000 开始，PL011 在
 * 0x09000000，GIC/外设位于 0x00000000..0x40000000 的 Device 窗口。
 * CPU 列表和 RAM 大小由编译期配置提供，运行时不解析 DTB。
 */

#if defined(__aarch64__) && KB_CONFIG_PLATFORM == KB_PLATFORM_QEMU_VIRT_AARCH64

#include "kb/kb.h"
#include "../common/platform.h"

static const struct kb_memory_region g_qemu_virt_memory_regions[] = {
    {
        KB_CONFIG_PLATFORM_RAM_BASE,
        KB_CONFIG_PLATFORM_RAM_SIZE,
        KB_MEMORY_USABLE,
        KB_MEMORY_FLAG_NONE
    }
};

static const struct kb_platform_desc g_qemu_virt_platform = {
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
    .memory_regions = g_qemu_virt_memory_regions,
    .memory_region_count =
        (uint32_t)(sizeof(g_qemu_virt_memory_regions) /
                   sizeof(g_qemu_virt_memory_regions[0])),
    .console_kind = KB_PLATFORM_CONSOLE_PL011,
    .console_base = KB_CONFIG_AARCH64_DEBUG_UART_BASE,
    .console_reg_shift = 0U,
    .psci_policy = KB_PLATFORM_PSCI_AUTO,
    .power_kind = KB_PLATFORM_POWER_PSCI,
    .flags = (KB_CONFIG_AARCH64_GICV3 != 0)
                 ? KB_PLATFORM_FLAG_GICV3
                 : 0ULL
};

const struct kb_platform_desc *kb_platform_desc(void)
{
    return &g_qemu_virt_platform;
}

#endif /* __aarch64__ */
