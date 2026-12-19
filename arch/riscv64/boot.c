/*
 * kb RISC-V 64 启动信息构造与 final handoff。
 *
 * 运行时不解析 DTS；平台内存窗口、CPU/hartid 列表、UART、SBI 电源策略
 * 来自 platform profile。入口 a1 传入的 DTB 只作为原始指针透传。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "kb/debug.h"
#include "kb/riscv64.h"
#include "internal.h"
#include "../../platform/common/platform.h"

STATIC_ASSERT(KB_RISCV64_STACK_SIZE == 16384U,
              "RV64 boot stack size must match entry.S/linker fragment");

struct kb_boot_info kb_riscv64_boot_info_storage;
static struct kb_cpu_info g_cpus[KB_CONFIG_RISCV64_MAX_CPUS];
static struct kb_riscv64_boot_state g_boot_state;

uint8_t kb_riscv64_boot_stacks[KB_CONFIG_RISCV64_MAX_CPUS *
                               KB_RISCV64_STACK_SIZE] ALIGNED(16);

uint64_t kb_riscv64_vma_offset(void)
{
    return kb_riscv64_vma_offset_value;
}

static NORETURN void boot_fail(const char *message)
{
#if KB_CONFIG_DEBUG
    kb_debug_puts(message);
    kb_debug_puts("\n");
#else
    (void)message;
#endif
    for (;;)
        __asm__ volatile("wfi");
}

static uint32_t build_cpu_table(const struct kb_platform_desc *platform,
                                uint64_t boot_hartid, bool *found_boot)
{
    uint32_t count = platform->cpu_count;
    uint32_t boot_cpu = 0U;

    if (count > KB_CONFIG_RISCV64_MAX_CPUS)
        count = KB_CONFIG_RISCV64_MAX_CPUS;

    *found_boot = false;
    for (uint32_t i = 0U; i < count; i++) {
        g_cpus[i].id = i;
        g_cpus[i].flags = 0U;
        g_cpus[i].hardware_id =
            platform->cpu_hw_base + (uint64_t)i * platform->cpu_hw_stride;
        if (g_cpus[i].hardware_id == boot_hartid) {
            boot_cpu = i;
            *found_boot = true;
        }
    }
    if (*found_boot)
        g_cpus[boot_cpu].flags = KB_CPU_FLAG_BOOT;
    return count;
}

NORETURN void kb_riscv64_fatal_exception(uint64_t cause, uint64_t epc,
                                         uint64_t tval)
{
#if KB_CONFIG_DEBUG
    kb_riscv64_debug_init();
    kb_debug_puts("kb: unexpected RV64 trap cause=");
    kb_debug_hex64(cause);
    kb_debug_puts(" epc=");
    kb_debug_hex64(epc);
    kb_debug_puts(" tval=");
    kb_debug_hex64(tval);
    kb_debug_puts("\n");
#else
    (void)cause;
    (void)epc;
    (void)tval;
#endif
    for (;;)
        __asm__ volatile("wfi");
}

NORETURN void kb_riscv64_bootstrap(void)
{
    const struct kb_platform_desc *platform = kb_platform_desc();
    const struct kb_boot_info *info = &kb_riscv64_boot_info_storage;
    uint64_t boot_hartid = kb_riscv64_saved_hartid;
    uint64_t dtb_pa = kb_riscv64_saved_dtb;
    uint64_t offset = kb_riscv64_vma_offset();
    const void *fdt_vma = NULL;
    uint32_t cpu_count;
    uint32_t memory_count;
    bool found_boot;
    uint64_t satp;
    uint64_t stvec;

    if (platform == NULL)
        boot_fail("kb: no platform profile");

#if KB_CONFIG_DEBUG
    kb_riscv64_debug_init();
#endif

    kb_riscv64_sbi_init();

    if (dtb_pa != 0U)
        fdt_vma = (const void *)(dtb_pa + offset);

    cpu_count = build_cpu_table(platform, boot_hartid, &found_boot);
    if (!found_boot)
        boot_fail("kb: boot hartid is not in the platform CPU list");

    memory_count = platform->memory_region_count;
    if (platform->memory_regions == NULL)
        memory_count = 0U;

    kb_riscv64_boot_info_storage.magic = KB_BOOT_INFO_MAGIC;
    kb_riscv64_boot_info_storage.version = KB_BOOT_INFO_VERSION;
    kb_riscv64_boot_info_storage.size =
        (uint16_t)sizeof(kb_riscv64_boot_info_storage);
    kb_riscv64_boot_info_storage.features = KB_FEATURE_MMU;
    if (cpu_count > 1U)
        kb_riscv64_boot_info_storage.features |= KB_FEATURE_SMP;
    if (fdt_vma != NULL)
        kb_riscv64_boot_info_storage.features |= KB_FEATURE_FDT;
    kb_riscv64_boot_info_storage.arch = KB_ARCH_RISCV64;
    kb_riscv64_boot_info_storage.boot_protocol = KB_BOOT_PROTOCOL_SBI;
    kb_riscv64_boot_info_storage.virt_mode = KB_VIRT_NONE;
    kb_riscv64_boot_info_storage.boot_cpu_id = 0U;
    for (uint32_t i = 0U; i < cpu_count; i++) {
        if (g_cpus[i].hardware_id == boot_hartid)
            kb_riscv64_boot_info_storage.boot_cpu_id = i;
    }
    kb_riscv64_boot_info_storage.cpu_count = cpu_count;
    kb_riscv64_boot_info_storage.memory_region_count = memory_count;
    kb_riscv64_boot_info_storage.platform_name = platform->name;
    kb_riscv64_boot_info_storage.bootloader_name = platform->bootloader_name;
    kb_riscv64_boot_info_storage.cmdline = platform->cmdline;
    kb_riscv64_boot_info_storage.memory_regions = platform->memory_regions;
    kb_riscv64_boot_info_storage.cpus = g_cpus;
    kb_riscv64_boot_info_storage.fdt = fdt_vma;
    kb_riscv64_boot_info_storage.fdt_size = 0U;
    kb_riscv64_boot_info_storage.acpi_rsdp = NULL;
    kb_riscv64_boot_info_storage.firmware_data = fdt_vma;
    kb_riscv64_boot_info_storage.firmware_data_size = 0U;

    satp = kb_riscv64_read_satp();
    stvec = kb_riscv64_read_stvec();
    g_boot_state.boot_hartid = boot_hartid;
    g_boot_state.sbi_spec_version = kb_riscv64_sbi_spec_version();
    g_boot_state.sbi_hsm_available = kb_riscv64_sbi_hsm_available();
    g_boot_state.sbi_srst_available = kb_riscv64_sbi_srst_available();
    g_boot_state.load_base = (uint64_t)((uintptr_t)kb_riscv64_entry - offset);
    g_boot_state.vma_offset = offset;
    g_boot_state.page_table_root_pa =
        (satp & ((1ULL << 44) - 1ULL)) << 12;
    g_boot_state.trap_base = stvec & ~3ULL;
    g_boot_state.boot_stack_top =
        (uint64_t)(uintptr_t)(kb_riscv64_boot_stacks + KB_RISCV64_STACK_SIZE);
    g_boot_state.fdt_pa = dtb_pa;
    kb_riscv64_boot_info_storage.arch_state = &g_boot_state;

#if KB_CONFIG_DEBUG
    kb_debug_puts("\nkb: riscv64 entry hartid=");
    kb_debug_hex64(boot_hartid);
    kb_debug_puts(" dtb=");
    kb_debug_hex64(dtb_pa);
    kb_debug_puts(" sbi_spec=");
    kb_debug_hex64(g_boot_state.sbi_spec_version);
    kb_debug_puts(" hsm=");
    kb_debug_hex64(g_boot_state.sbi_hsm_available);
    kb_debug_puts(" srst=");
    kb_debug_hex64(g_boot_state.sbi_srst_available);
    kb_debug_puts("\nkb: load_base=");
    kb_debug_hex64(g_boot_state.load_base);
    kb_debug_puts(" vma_offset=");
    kb_debug_hex64(g_boot_state.vma_offset);
    kb_debug_puts(" root_pa=");
    kb_debug_hex64(g_boot_state.page_table_root_pa);
    kb_debug_puts("\n");
    if (platform->memory_regions != NULL) {
        for (uint32_t i = 0U; i < memory_count; i++) {
            kb_debug_puts("kb: memory base=");
            kb_debug_hex64(platform->memory_regions[i].base);
            kb_debug_puts(" size=");
            kb_debug_hex64(platform->memory_regions[i].size);
            kb_debug_puts(" type=");
            kb_debug_hex64(platform->memory_regions[i].type);
            kb_debug_puts("\n");
        }
    }
    kb_debug_puts("kb: platform=");
    kb_debug_puts(kb_riscv64_boot_info_storage.platform_name);
    kb_debug_puts(" cpu_count=");
    kb_debug_hex64(kb_riscv64_boot_info_storage.cpu_count);
    kb_debug_puts(" memory_regions=");
    kb_debug_hex64(kb_riscv64_boot_info_storage.memory_region_count);
    kb_debug_puts("\nkb: handoff -> kb_payload_entry\n");
#endif

    kb_payload_entry(info);

    for (;;)
        __asm__ volatile("wfi");
}

const struct kb_boot_info *kb_riscv64_boot_info(void)
{
    return &kb_riscv64_boot_info_storage;
}
