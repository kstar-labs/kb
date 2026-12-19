/*
 * kb x86_64 boot info 构造与最终 handoff。
 *
 * 这里只处理启动所需的最小 Multiboot1 子集：memory map、cmdline 和
 * bootloader name。平台描述目前来自编译期 profile（QEMU q35 + CPU 数量）。
 */

#include "kb/kb.h"
#include "kb/config.h"
#include "kb/debug.h"
#include "kb/x86_64.h"
#include "../../platform/common/platform.h"
#include "internal.h"
#include "multiboot.h"

static struct kb_boot_info g_boot_info;
static struct kb_memory_region g_memory_regions[KB_CONFIG_MAX_MEMORY_REGIONS];
static struct kb_cpu_info g_cpus[KB_CONFIG_CPU_COUNT];
static struct kb_x86_64_boot_state g_x86_64_boot_state;

/* 由 kb_boot.ld 提供；恒等链接时值为 0，高地址链接时为 VA - PA。 */
extern char __kb_vma_offset[];

static uintptr_t phys_to_virt(uintptr_t address)
{
    return address + (uintptr_t)__kb_vma_offset;
}

static NORETURN void boot_fail(const char *message)
{
#if KB_CONFIG_DEBUG
    kb_debug_puts(message);
    kb_debug_puts("\n");
#else
    (void)message;
#endif
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

static uint32_t map_memory_type(uint32_t multiboot_type)
{
    switch (multiboot_type) {
    case 1U:
        return KB_MEMORY_USABLE;
    case 2U:
        return KB_MEMORY_RESERVED;
    case 3U:
        return KB_MEMORY_ACPI_RECLAIM;
    case 4U:
        return KB_MEMORY_ACPI_NVS;
    case 5U:
        return KB_MEMORY_BAD;
    default:
        return KB_MEMORY_RESERVED;
    }
}

static void add_memory_region(uint64_t base, uint64_t size, uint32_t type,
                              uint32_t *count)
{
    if (size == 0U)
        return;
    if (*count >= KB_CONFIG_MAX_MEMORY_REGIONS)
        boot_fail("kb: too many memory regions");
    g_memory_regions[*count].base = base;
    g_memory_regions[*count].size = size;
    g_memory_regions[*count].type = type;
    g_memory_regions[*count].flags = KB_MEMORY_FLAG_NONE;
    (*count)++;
}

static uint32_t copy_memory_map(const struct kb_multiboot_info *mb)
{
    uint32_t count = 0U;
    uintptr_t cursor;
    uintptr_t end;

    if ((mb->flags & KB_MULTIBOOT_INFO_MEM_MAP) != 0U &&
        mb->mmap_addr != 0U && mb->mmap_length != 0U) {
        cursor = (uintptr_t)mb->mmap_addr;
        end = cursor + (uintptr_t)mb->mmap_length;

        while (cursor + sizeof(uint32_t) <= end) {
            const struct kb_multiboot_mmap_entry *entry =
                (const struct kb_multiboot_mmap_entry *)cursor;
            uintptr_t next;

            if (entry->size < 20U)
                boot_fail("kb: invalid multiboot mmap entry");
            next = cursor + (uintptr_t)entry->size + sizeof(uint32_t);
            if (next > end || next <= cursor)
                boot_fail("kb: corrupt multiboot mmap length");

            add_memory_region(entry->base_addr, entry->length,
                              map_memory_type(entry->type), &count);
            cursor = next;
        }
        if (cursor != end)
            boot_fail("kb: truncated multiboot mmap");
        return count;
    }

    if ((mb->flags & KB_MULTIBOOT_INFO_MEMORY) != 0U) {
        uint64_t lower = (uint64_t)mb->mem_lower * 1024ULL;
        uint64_t upper = (uint64_t)mb->mem_upper * 1024ULL;

        if (lower > 0U)
            add_memory_region(0U, lower, KB_MEMORY_USABLE, &count);
        if (lower < 0x100000ULL)
            add_memory_region(lower, 0x100000ULL - lower,
                              KB_MEMORY_RESERVED, &count);
        if (upper > 0U)
            add_memory_region(0x100000ULL, upper, KB_MEMORY_USABLE,
                              &count);
        return count;
    }

    boot_fail("kb: bootloader supplied no memory information");
}

static void init_boot_info(const struct kb_multiboot_info *mb)
{
    const struct kb_platform_desc *platform = kb_platform_desc();
    const char *loader = NULL;
    const char *cmdline = NULL;
    uint32_t cpu_count;

    g_x86_64_boot_state.gdt = kb_x86_64_boot_gdt;
    g_x86_64_boot_state.pml4 = kb_x86_64_boot_pml4;
    g_x86_64_boot_state.stack_top =
        (uintptr_t)kb_x86_64_boot_stack_top;

    g_boot_info.magic = KB_BOOT_INFO_MAGIC;
    g_boot_info.version = KB_BOOT_INFO_VERSION;
    g_boot_info.size = (uint16_t)sizeof(g_boot_info);
    g_boot_info.features = KB_FEATURE_MMU;
    g_boot_info.arch = KB_ARCH_X86_64;
    g_boot_info.boot_protocol = KB_BOOT_PROTOCOL_MULTIBOOT1;
    g_boot_info.virt_mode = KB_VIRT_NONE;
    g_boot_info.boot_cpu_id = 0U;
    cpu_count = (platform != NULL) ? platform->cpu_count : 0U;
    if (cpu_count == 0U || cpu_count > (uint32_t)KB_CONFIG_CPU_COUNT)
        cpu_count = (uint32_t)KB_CONFIG_CPU_COUNT;
    g_boot_info.cpu_count = cpu_count;
    if (g_boot_info.cpu_count > 1U)
        g_boot_info.features |= KB_FEATURE_SMP;

    if ((mb->flags & KB_MULTIBOOT_INFO_BOOT_LOADER_NAME) != 0U &&
        mb->boot_loader_name != 0U)
        loader = (const char *)phys_to_virt((uintptr_t)mb->boot_loader_name);
    if ((mb->flags & KB_MULTIBOOT_INFO_CMDLINE) != 0U &&
        mb->cmdline != 0U)
        cmdline = (const char *)phys_to_virt((uintptr_t)mb->cmdline);

    g_boot_info.platform_name =
        (platform != NULL) ? platform->name : "qemu-q35";
    g_boot_info.bootloader_name = loader;
    g_boot_info.cmdline = cmdline;
    g_boot_info.memory_region_count = copy_memory_map(mb);
    g_boot_info.memory_regions = g_memory_regions;

    for (uint32_t cpu = 0U; cpu < cpu_count; cpu++) {
        g_cpus[cpu].id = cpu;
        g_cpus[cpu].flags = (cpu == 0U) ? KB_CPU_FLAG_BOOT : 0U;
        g_cpus[cpu].hardware_id =
            (platform != NULL)
                ? (platform->cpu_hw_base +
                   (uint64_t)cpu * platform->cpu_hw_stride)
                : (uint64_t)cpu;
    }
    g_boot_info.cpus = g_cpus;

    g_boot_info.fdt = NULL;
    g_boot_info.fdt_size = 0U;
    g_boot_info.acpi_rsdp = NULL;
    g_boot_info.firmware_data = (const void *)phys_to_virt((uintptr_t)mb);
    g_boot_info.firmware_data_size = sizeof(*mb);
    g_boot_info.arch_state = &g_x86_64_boot_state;
}

NORETURN void kb_x86_64_bootstrap(uint32_t magic, uint32_t info_phys)
{
    const struct kb_multiboot_info *mb;
    const struct kb_boot_info *info = &g_boot_info;

#if KB_CONFIG_DEBUG
    kb_x86_64_debug_init();
    /* 32 位入口和 64 位阶段已分别发出 K/L 心跳；这里另起一行。 */
    kb_debug_puts("\n");
    kb_debug_puts("kb: x86_64 multiboot1 entry\n");
#endif

    if (magic != KB_MULTIBOOT_BOOTLOADER_MAGIC)
        boot_fail("kb: bad multiboot magic");
    if (info_phys == 0U)
        boot_fail("kb: null multiboot info");

    mb = (const struct kb_multiboot_info *)(uintptr_t)info_phys;
    init_boot_info(mb);

#if KB_CONFIG_DEBUG
    kb_debug_puts("kb: platform=");
    kb_debug_puts(info->platform_name);
    kb_debug_puts(" cpu_count=");
    kb_debug_hex64(info->cpu_count);
    kb_debug_puts(" memory_regions=");
    kb_debug_hex64(info->memory_region_count);
    kb_debug_puts("\n");
    if (info->bootloader_name != NULL) {
        kb_debug_puts("kb: bootloader=");
        kb_debug_puts(info->bootloader_name);
        kb_debug_puts("\n");
    }
    kb_debug_puts("kb: handoff -> kb_payload_entry\n");
#endif

    kb_payload_entry(info);

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

const struct kb_boot_info *kb_x86_64_boot_info(void)
{
    return &g_boot_info;
}
