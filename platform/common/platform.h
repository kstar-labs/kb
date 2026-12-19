#ifndef KB_PLATFORM_COMMON_H
#define KB_PLATFORM_COMMON_H

#include "ktypes.h"
#include "kb/kb.h"
#include "kb/config.h"

/*
 * kb platform-first 的公共描述符。
 *
 * platform/<name>/platform.c 提供板级早期资源；arch/<arch>/ 只消费这些
 * 描述并把架构实现落到页表、异常向量、PSCI、AP 启动等通用路径上。
 * kb 运行时不解析 DTS；这些值由开发者或工具阅读 DTS/平台手册后填写。
 */

struct kb_phys_region {
    uint64_t base;
    uint64_t size;
};

#define KB_PLATFORM_MAX_MAP_REGIONS 8U

enum kb_platform_console {
    KB_PLATFORM_CONSOLE_NONE = 0,
    KB_PLATFORM_CONSOLE_PL011,
    KB_PLATFORM_CONSOLE_8250,
    KB_PLATFORM_CONSOLE_COM1
};

enum kb_platform_power {
    KB_PLATFORM_POWER_NONE = 0,
    KB_PLATFORM_POWER_PSCI,
    KB_PLATFORM_POWER_QEMU_Q35,
    KB_PLATFORM_POWER_SBI
};

enum kb_platform_psci_policy {
    KB_PLATFORM_PSCI_AUTO = 0,
    KB_PLATFORM_PSCI_NONE,
    KB_PLATFORM_PSCI_HVC,
    KB_PLATFORM_PSCI_SMC
};

#define KB_PLATFORM_FLAG_GICV3 (1ULL << 0)

struct kb_platform_desc {
    const char *name;
    const char *bootloader_name;
    const char *cmdline;

    uint32_t cpu_count;
    uint64_t cpu_hw_base;
    uint64_t cpu_hw_stride;

    /*
     * 早期 MMU 映射窗口内联在描述符中：mmu.c 在分页前会访问这些值，
     * 内联数组避免依赖高地址指针字段（编译器可能把指针常量折叠成
     * PC 相对地址）。
     */
    struct kb_phys_region normal_regions[KB_PLATFORM_MAX_MAP_REGIONS];
    uint32_t normal_region_count;
    struct kb_phys_region device_regions[KB_PLATFORM_MAX_MAP_REGIONS];
    uint32_t device_region_count;

    /* 直接填入 boot info 的 memory map；x86_64 仍由 Multiboot 提供。 */
    const struct kb_memory_region *memory_regions;
    uint32_t memory_region_count;

    uint32_t console_kind;
    uint64_t console_base;
    uint32_t console_reg_shift;

    uint32_t psci_policy;
    uint32_t power_kind;
    uint64_t flags;
};

const struct kb_platform_desc *kb_platform_desc(void);

#endif /* KB_PLATFORM_COMMON_H */
