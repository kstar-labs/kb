#ifndef KB_KB_H
#define KB_KB_H

#include "ktypes.h"

#define KB_BOOT_INFO_MAGIC   0x4B424F4FU /* "KBOO" */
#define KB_BOOT_INFO_VERSION 1U

enum kb_arch {
    KB_ARCH_UNKNOWN = 0,
    KB_ARCH_X86_64 = 1,
    KB_ARCH_AARCH64 = 2,
    KB_ARCH_RISCV64 = 3
};

enum kb_boot_protocol {
    KB_BOOT_PROTOCOL_UNKNOWN = 0,
    KB_BOOT_PROTOCOL_MULTIBOOT1 = 1,
    KB_BOOT_PROTOCOL_ARM64_IMAGE = 2,
    KB_BOOT_PROTOCOL_SBI = 3
};

enum kb_virt_mode {
    KB_VIRT_NONE = 0,
    KB_VIRT_VHE = 1
};

enum kb_memory_type {
    KB_MEMORY_USABLE = 1,
    KB_MEMORY_RESERVED = 2,
    KB_MEMORY_ACPI_RECLAIM = 3,
    KB_MEMORY_ACPI_NVS = 4,
    KB_MEMORY_BAD = 5
};

#define KB_MEMORY_FLAG_NONE 0U
#define KB_CPU_FLAG_BOOT    (1U << 0)

#define KB_FEATURE_MMU  (1ULL << 0)
#define KB_FEATURE_SMP  (1ULL << 1)
#define KB_FEATURE_VHE  (1ULL << 2)
#define KB_FEATURE_FDT  (1ULL << 3)
#define KB_FEATURE_ACPI (1ULL << 4)

struct kb_memory_region {
    uint64_t base;
    uint64_t size;
    uint32_t type;
    uint32_t flags;
};

struct kb_cpu_info {
    uint32_t id;          /* 逻辑 CPU 编号 */
    uint32_t flags;
    uint64_t hardware_id; /* x86 APIC ID / AArch64 MPIDR / RISC-V hartid */
};

/*
 * 指针语义：所有指针字段都指向 handoff 后 payload 地址空间中的虚拟地址。
 * memory_regions 数组里的 base/size 仍表示物理内存地址/长度。
 * 高地址链接（VA != PA）时，kb 会把 Multiboot/FDT 提供的物理指针转换成
 * 对应的高地址别名；payload 可以直接按自己的虚拟地址空间访问它们。
 */
struct kb_boot_info {
    uint32_t magic;
    uint16_t version;
    uint16_t size;

    uint64_t features;
    uint32_t arch;
    uint32_t boot_protocol;
    uint32_t virt_mode;
    uint32_t boot_cpu_id;
    uint32_t cpu_count;
    uint32_t memory_region_count;

    const char *platform_name;
    const char *bootloader_name;
    const char *cmdline;

    const struct kb_memory_region *memory_regions;
    const struct kb_cpu_info *cpus;

    const void *fdt;
    uint64_t fdt_size;
    const void *acpi_rsdp;

    const void *firmware_data;
    uint64_t firmware_data_size;

    const void *arch_state;
};

enum kb_status {
    KB_OK = 0,
    KB_ERR_ARGUMENT = 1,
    KB_ERR_UNSUPPORTED = 2,
    KB_ERR_RESOURCE = 3
};

typedef void (*kb_cpu_entry_fn)(uint32_t cpu_id, void *arg);

NORETURN void kb_system_poweroff(void);
NORETURN void kb_system_reset(void);

/*
 * 启动一个 AP。调用者负责提供该 CPU 的早期栈顶和 C 入口；kb 保证 AP
 * 经过架构初始化后以 (cpu_id, arg) 调用 entry。返回只表示 INIT/SIPI
 * 已经发出，调用者仍需等待 CPU 自己报告 online。
 *
 * 当前 x86_64 实现要求 BSP 已初始化本地 APIC（SVR enable）；kb 只投递
 * INIT/SIPI，不接管内核的 LAPIC 中断、定时器或向量分配。一次只应启动
 * 一个 AP，并在它报告 online 后再启动下一个。
 */
enum kb_status kb_cpu_start(uint32_t cpu_id, uintptr_t stack_top,
                            kb_cpu_entry_fn entry, void *arg);

/*
 * 最终 handoff：payload 必须定义这个符号，由 kb 在 boot info 构造完成后调用。
 */
void kb_payload_entry(const struct kb_boot_info *info);

#endif /* KB_KB_H */
