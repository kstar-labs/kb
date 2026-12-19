/*
 * QEMU q35 / x86_64 平台 profile。
 *
 * 内存 map 仍来自 Multiboot；平台只描述 x86_64 早期启动需要的固定资源：
 * COM1 调试串口和 QEMU q35 的关机/复位方式。
 */

#if defined(__x86_64__) && KB_CONFIG_PLATFORM == KB_PLATFORM_QEMU_Q35_X86_64

#include "kb/kb.h"
#include "../common/platform.h"

static const struct kb_platform_desc g_qemu_q35_platform = {
    .name = "qemu-q35",
    .bootloader_name = NULL,
    .cmdline = NULL,
    .cpu_count = KB_CONFIG_CPU_COUNT,
    .cpu_hw_base = 0ULL,
    .cpu_hw_stride = 1ULL,
    .normal_region_count = 0U,
    .device_region_count = 0U,
    .memory_regions = NULL,
    .memory_region_count = 0U,
    .console_kind = KB_PLATFORM_CONSOLE_COM1,
    .console_base = 0x3F8ULL,
    .console_reg_shift = 0U,
    .psci_policy = KB_PLATFORM_PSCI_NONE,
    .power_kind = KB_PLATFORM_POWER_QEMU_Q35,
    .flags = 0ULL
};

const struct kb_platform_desc *kb_platform_desc(void)
{
    return &g_qemu_q35_platform;
}

#endif /* __x86_64__ */
