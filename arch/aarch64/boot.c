/*
 * kb AArch64 启动环境与 boot info 构造。
 *
 * BSP 在 MMU 打开前调用 kb_aarch64_cpu_setup() 处理 EL1/EL2/VHE，
 * 打开 MMU 后进入 kb_aarch64_bootstrap()：从 platform profile 填充
 * boot info，最后调用 payload 的 kb_payload_entry()。
 *
 * 运行时不解析 DTS。内存窗口、CPU 列表、UART、PSCI 策略都由
 * platform/<name>/platform.c 提供；x0 传入的 DTB 只作为原始指针透传
 * 给 payload（fdt_size 当前为 0，表示 kb 未解析）。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "kb/debug.h"
#include "kb/aarch64.h"
#include "internal.h"
#include "../../platform/common/platform.h"

STATIC_ASSERT(KB_AARCH64_STACK_SIZE == 16384U,
              "AArch64 boot stack size must match entry.S/linker fragment");
STATIC_ASSERT(KB_AARCH64_EL2_STACK_SIZE == 16384U,
              "AArch64 EL2 stack size must match entry.S/linker fragment");

struct kb_boot_info kb_aarch64_boot_info_storage;
static struct kb_cpu_info g_cpus[KB_CONFIG_AARCH64_MAX_CPUS];
static struct kb_aarch64_boot_state g_aarch64_boot_state;

uint8_t kb_aarch64_boot_stacks[KB_CONFIG_AARCH64_MAX_CPUS * KB_AARCH64_STACK_SIZE]
    ALIGNED(16);
uint8_t kb_aarch64_el2_stacks[KB_CONFIG_AARCH64_MAX_CPUS *
                              KB_AARCH64_EL2_STACK_SIZE] ALIGNED(16);

static uint32_t g_boot_el;
static uint32_t g_current_el;
static uint32_t g_vhe_enabled;
static uint32_t g_psci_proxy;

static uintptr_t vma_offset(void)
{
    return (uintptr_t)__kb_vma_offset;
}

static uint32_t platform_psci_policy(void)
{
    return kb_platform_desc()->psci_policy;
}

static void setup_gicv3_el2(void)
{
    uint64_t value;

    if ((kb_platform_desc()->flags & KB_PLATFORM_FLAG_GICV3) == 0U)
        return;

    __asm__ volatile("mrs %0, S3_4_C12_C9_5" : "=r"(value));
    value |= 0xFULL; /* SRE | DFB | DIB | Enable */
    __asm__ volatile("msr S3_4_C12_C9_5, %0" : : "r"(value) : "memory");
    __asm__ volatile("isb" ::: "memory");
}

#if KB_CONFIG_AARCH64_VHE
static void setup_vhe(void)
{
    uint64_t hcr = kb_aarch64_read_hcr_el2();
    uint64_t cptr = kb_aarch64_read_cptr_el2();

    /* HCR_EL2: E2H | TGE | RW，并关闭 SMC trap。 */
    hcr |= (1ULL << 34) | (1ULL << 27) | (1ULL << 31);
    hcr &= ~(1ULL << 19);
    kb_aarch64_write_hcr_el2(hcr);

    /* 允许 payload 自己打开 FP/SIMD，但 kb 阶段不默认放行 EL0 FP。 */
    cptr &= ~(1ULL << 10); /* TFP */
    kb_aarch64_write_cptr_el2(cptr);

    /*
     * VHE 下 CNTHCTL_EL2 使用 CNTKCTL_EL1 布局：
     * bit0 EL0PCTEN，bit10 EL1PCTEN，bit11 EL1PCEN。
     */
    kb_aarch64_write_cnthctl_el2((1ULL << 0) | (1ULL << 10) | (1ULL << 11));
    kb_aarch64_write_cntvoff_el2(0U);
    setup_gicv3_el2();
    __asm__ volatile("isb" ::: "memory");
}
#endif

static void setup_el2_to_el1(uint64_t el1_entry, uintptr_t boot_stack_top)
{
    uint64_t hcr = kb_aarch64_read_hcr_el2();
    uint64_t cptr = kb_aarch64_read_cptr_el2();

    /* HCR_EL2: EL1 使用 AArch64；TSC 让 EL1 SMC trap 到 EL2 proxy。 */
    hcr &= ~((1ULL << 34) | (1ULL << 27)); /* E2H, TGE */
    hcr |= (1ULL << 31);                   /* RW */
#if KB_CONFIG_AARCH64_EL2_PSCI_PROXY
    hcr |= (1ULL << 19);                   /* TSC */
#else
    hcr &= ~(1ULL << 19);
#endif
    kb_aarch64_write_hcr_el2(hcr);

    cptr &= ~(1ULL << 10); /* TFP */
    kb_aarch64_write_cptr_el2(cptr);

    /*
     * 非 VHE 布局：bit0 EL1PCTEN，bit1 EL1PCEN，bit8 EL0PCTEN。
     */
    kb_aarch64_write_cnthctl_el2((1ULL << 0) | (1ULL << 1) | (1ULL << 8));
    kb_aarch64_write_cntvoff_el2(0U);
    setup_gicv3_el2();

    kb_aarch64_write_vbar_el2((uint64_t)(uintptr_t)kb_aarch64_el2_vectors);
    kb_aarch64_write_spsr_el2(0x3C5ULL); /* EL1h, DAIF masked */
    kb_aarch64_write_elr_el2(el1_entry);
    kb_aarch64_write_sp_el1((uint64_t)boot_stack_top);
    __asm__ volatile("isb" ::: "memory");
}

uint32_t kb_aarch64_cpu_setup(uint32_t is_ap, uint32_t cpu_id)
{
    uint64_t current_el = kb_aarch64_read_current_el();
    uintptr_t boot_stack_top;
    uint32_t active_vhe = 0U;
    uint32_t resulting_el;

    if (cpu_id >= KB_CONFIG_AARCH64_MAX_CPUS)
        return KB_AARCH64_SETUP_FAIL;

    boot_stack_top = (uintptr_t)&kb_aarch64_boot_stacks[0] +
                     ((uintptr_t)cpu_id + 1U) * KB_AARCH64_STACK_SIZE;

    if (current_el == 3U) {
#if KB_CONFIG_DEBUG
        kb_aarch64_debug_init();
        kb_debug_puts("kb: EL3 is not supported\n");
#endif
        return KB_AARCH64_SETUP_FAIL;
    }

    if (current_el == 1U) {
        resulting_el = 1U;
    } else if (current_el == 2U) {
        uint64_t entry =
            is_ap ? (uint64_t)(uintptr_t)kb_aarch64_ap_el1_entry
                  : (uint64_t)(uintptr_t)kb_aarch64_el1_entry;

#if KB_CONFIG_AARCH64_VHE
        uint32_t vh = (uint32_t)((kb_aarch64_read_id_aa64mmfr1() >> 8) & 0xFU);

        if (vh != 0U) {
            setup_vhe();
            active_vhe = 1U;
            resulting_el = 2U;
        } else
#endif
        {
            setup_el2_to_el1(entry, boot_stack_top);
            resulting_el = 1U;
        }
    } else {
        return KB_AARCH64_SETUP_FAIL;
    }

    if (!is_ap) {
        g_boot_el = (uint32_t)current_el;
        g_current_el = resulting_el;
        g_vhe_enabled = active_vhe;
        g_psci_proxy = (current_el == 2U && active_vhe == 0U &&
                        KB_CONFIG_AARCH64_EL2_PSCI_PROXY)
                           ? 1U
                           : 0U;
    }

    return (current_el == 2U && active_vhe == 0U) ? KB_AARCH64_SETUP_DESCEND
                                                  : KB_AARCH64_SETUP_STAY;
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
        __asm__ volatile("wfe");
}

static uint32_t select_psci_method(void)
{
    uint32_t method = KB_AARCH64_PSCI_NONE;

    switch (platform_psci_policy()) {
    case KB_PLATFORM_PSCI_NONE:
        method = KB_AARCH64_PSCI_NONE;
        break;
    case KB_PLATFORM_PSCI_HVC:
        method = KB_AARCH64_PSCI_HVC;
        break;
    case KB_PLATFORM_PSCI_SMC:
        method = KB_AARCH64_PSCI_SMC;
        break;
    case KB_PLATFORM_PSCI_AUTO:
    default:
        method = (g_boot_el == 2U) ? KB_AARCH64_PSCI_SMC
                                   : KB_AARCH64_PSCI_HVC;
        break;
    }

    if (g_boot_el == 2U && g_vhe_enabled == 0U &&
        KB_CONFIG_AARCH64_EL2_PSCI_PROXY == 0)
        method = KB_AARCH64_PSCI_NONE;
    return method;
}

static uint32_t build_cpu_table(const struct kb_platform_desc *platform)
{
    uint32_t count = platform->cpu_count;

    if (count > KB_CONFIG_AARCH64_MAX_CPUS)
        count = KB_CONFIG_AARCH64_MAX_CPUS;
    if (count == 0U)
        count = 1U;

    for (uint32_t i = 0U; i < count; i++) {
        g_cpus[i].id = i;
        g_cpus[i].flags = 0U;
        g_cpus[i].hardware_id =
            platform->cpu_hw_base + (uint64_t)i * platform->cpu_hw_stride;
    }
    return count;
}

static void select_boot_cpu(uint32_t cpu_count)
{
    uint64_t mpidr = kb_aarch64_read_mpidr() & 0xFF00FFFFFFULL;
    uint32_t boot_cpu = 0U;
    uint32_t i;

    for (i = 0U; i < cpu_count; i++) {
        if ((g_cpus[i].hardware_id & 0xFF00FFFFFFULL) == mpidr) {
            boot_cpu = i;
            break;
        }
    }
    for (i = 0U; i < cpu_count; i++)
        g_cpus[i].flags = (i == boot_cpu) ? KB_CPU_FLAG_BOOT : 0U;

    kb_aarch64_boot_info_storage.boot_cpu_id = boot_cpu;
}

NORETURN void kb_aarch64_fatal_exception(void)
{
#if KB_CONFIG_DEBUG
    kb_aarch64_debug_init();
    kb_debug_puts("kb: unexpected AArch64 exception\n");
#endif
    for (;;)
        __asm__ volatile("wfe");
}

NORETURN void kb_aarch64_bootstrap(void)
{
    const struct kb_platform_desc *platform = kb_platform_desc();
    const struct kb_boot_info *info = &kb_aarch64_boot_info_storage;
    uint64_t dtb_pa = kb_aarch64_saved_dtb;
    const void *fdt_vma = NULL;
    uint32_t method;
    uint32_t cpu_count;
    uint32_t memory_count;

    if (platform == NULL)
        boot_fail("kb: no platform profile");

#if KB_CONFIG_DEBUG
    kb_aarch64_debug_init();
#endif

    if (dtb_pa != 0U)
        fdt_vma = (const void *)(dtb_pa + (uint64_t)vma_offset());

    cpu_count = build_cpu_table(platform);
    memory_count = platform->memory_region_count;
    if (platform->memory_regions == NULL)
        memory_count = 0U;

    method = select_psci_method();
    kb_aarch64_psci_setup(method, 0U, 0U, 0U);

    kb_aarch64_boot_info_storage.magic = KB_BOOT_INFO_MAGIC;
    kb_aarch64_boot_info_storage.version = KB_BOOT_INFO_VERSION;
    kb_aarch64_boot_info_storage.size =
        (uint16_t)sizeof(kb_aarch64_boot_info_storage);
    kb_aarch64_boot_info_storage.features = KB_FEATURE_MMU;
    if (cpu_count > 1U)
        kb_aarch64_boot_info_storage.features |= KB_FEATURE_SMP;
    if (g_vhe_enabled != 0U)
        kb_aarch64_boot_info_storage.features |= KB_FEATURE_VHE;
    if (fdt_vma != NULL)
        kb_aarch64_boot_info_storage.features |= KB_FEATURE_FDT;
    kb_aarch64_boot_info_storage.arch = KB_ARCH_AARCH64;
    kb_aarch64_boot_info_storage.boot_protocol = KB_BOOT_PROTOCOL_ARM64_IMAGE;
    kb_aarch64_boot_info_storage.virt_mode = (g_vhe_enabled != 0U)
                                                 ? KB_VIRT_VHE
                                                 : KB_VIRT_NONE;
    kb_aarch64_boot_info_storage.cpu_count = cpu_count;
    kb_aarch64_boot_info_storage.memory_region_count = memory_count;

    select_boot_cpu(cpu_count);

    kb_aarch64_boot_info_storage.platform_name = platform->name;
    kb_aarch64_boot_info_storage.bootloader_name = platform->bootloader_name;
    kb_aarch64_boot_info_storage.cmdline = platform->cmdline;
    kb_aarch64_boot_info_storage.memory_regions = platform->memory_regions;
    kb_aarch64_boot_info_storage.cpus = g_cpus;
    kb_aarch64_boot_info_storage.fdt = fdt_vma;
    kb_aarch64_boot_info_storage.fdt_size = 0U;
    kb_aarch64_boot_info_storage.acpi_rsdp = NULL;
    kb_aarch64_boot_info_storage.firmware_data = fdt_vma;
    kb_aarch64_boot_info_storage.firmware_data_size = 0U;

    g_aarch64_boot_state.boot_el = g_boot_el;
    g_aarch64_boot_state.current_el = g_current_el;
    g_aarch64_boot_state.psci_method = method;
    g_aarch64_boot_state.vhe_enabled = g_vhe_enabled;
    g_aarch64_boot_state.psci_proxy = g_psci_proxy;
    g_aarch64_boot_state.load_base =
        (uint64_t)((uintptr_t)kb_aarch64_image_header - vma_offset());
    g_aarch64_boot_state.vma_offset = (uint64_t)vma_offset();
    g_aarch64_boot_state.ttbr0_pa = kb_aarch64_read_ttbr0_el1();
    g_aarch64_boot_state.ttbr1_pa = (vma_offset() == 0U)
                                        ? 0U
                                        : kb_aarch64_read_ttbr1_el1();
    g_aarch64_boot_state.vector_base =
        (uint64_t)(uintptr_t)kb_aarch64_el1_vectors;
    g_aarch64_boot_state.boot_stack_top =
        (uint64_t)(uintptr_t)(kb_aarch64_boot_stacks + KB_AARCH64_STACK_SIZE);
    g_aarch64_boot_state.fdt_pa = dtb_pa;
    kb_aarch64_boot_info_storage.arch_state = &g_aarch64_boot_state;

#if KB_CONFIG_DEBUG
    kb_debug_puts("\n");
    kb_debug_puts("kb: aarch64 entry boot_el=");
    kb_debug_hex64(g_aarch64_boot_state.boot_el);
    kb_debug_puts(" current_el=");
    kb_debug_hex64(g_aarch64_boot_state.current_el);
    kb_debug_puts(" vhe=");
    kb_debug_hex64(g_aarch64_boot_state.vhe_enabled);
    kb_debug_puts(" dtb=");
    kb_debug_hex64(dtb_pa);
    kb_debug_puts("\nkb: load_base=");
    kb_debug_hex64(g_aarch64_boot_state.load_base);
    kb_debug_puts(" vma_offset=");
    kb_debug_hex64(g_aarch64_boot_state.vma_offset);
    kb_debug_puts(" psci=");
    kb_debug_hex64(g_aarch64_boot_state.psci_method);
    kb_debug_puts(" psci_version=");
    kb_debug_hex64(kb_aarch64_psci_version());
    kb_debug_puts("\n");
    if (platform->memory_regions != NULL) {
        for (uint32_t i = 0U; i < memory_count; i++) {
            kb_debug_puts("kb: memory base=");
            kb_debug_hex64(platform->memory_regions[i].base);
            kb_debug_puts(" size=");
            kb_debug_hex64(platform->memory_regions[i].size);
            kb_debug_puts("\n");
        }
    }
    kb_debug_puts("kb: platform=");
    kb_debug_puts(kb_aarch64_boot_info_storage.platform_name);
    kb_debug_puts(" cpu_count=");
    kb_debug_hex64(kb_aarch64_boot_info_storage.cpu_count);
    kb_debug_puts(" memory_regions=");
    kb_debug_hex64(kb_aarch64_boot_info_storage.memory_region_count);
    kb_debug_puts("\nkb: handoff -> kb_payload_entry\n");
#endif

    kb_payload_entry(info);

    for (;;)
        __asm__ volatile("wfe");
}

const struct kb_boot_info *kb_aarch64_boot_info(void)
{
    return &kb_aarch64_boot_info_storage;
}
