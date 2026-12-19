#define KB_IMPLEMENTATION
#include "kb.h"

static uint8_t ap_stack[16384] ALIGNED(16);
static volatile uint32_t ap_online;

static void ap_entry(uint32_t cpu_id, void *arg)
{
    (void)arg;
    kb_debug_puts("TEST: AP online cpu=");
    kb_debug_hex64(cpu_id);
    kb_debug_puts("\n");
    ap_online = cpu_id + 1U;
    __asm__ volatile("fence rw, rw" ::: "memory");
    for (;;)
        __asm__ volatile("wfi");
}

void kb_payload_entry(const struct kb_boot_info *info)
{
    const struct kb_riscv64_boot_state *state =
        (const struct kb_riscv64_boot_state *)info->arch_state;
    uint32_t i;

    kb_debug_puts("TEST: start\n");
    kb_debug_puts("TEST: magic=");
    kb_debug_hex64(info->magic);
    kb_debug_puts(" version=");
    kb_debug_hex64(info->version);
    kb_debug_puts(" size=");
    kb_debug_hex64(info->size);
    kb_debug_puts("\nTEST: arch=");
    kb_debug_hex64(info->arch);
    kb_debug_puts(" protocol=");
    kb_debug_hex64(info->boot_protocol);
    kb_debug_puts(" virt_mode=");
    kb_debug_hex64(info->virt_mode);
    kb_debug_puts(" features=");
    kb_debug_hex64(info->features);
    kb_debug_puts("\n");

    if (state != NULL) {
        kb_debug_puts("TEST: hartid=");
        kb_debug_hex64(state->boot_hartid);
        kb_debug_puts(" sbi_spec=");
        kb_debug_hex64(state->sbi_spec_version);
        kb_debug_puts(" hsm=");
        kb_debug_hex64(state->sbi_hsm_available);
        kb_debug_puts(" srst=");
        kb_debug_hex64(state->sbi_srst_available);
        kb_debug_puts("\nTEST: load_base=");
        kb_debug_hex64(state->load_base);
        kb_debug_puts(" vma_offset=");
        kb_debug_hex64(state->vma_offset);
        kb_debug_puts("\nTEST: root_pa=");
        kb_debug_hex64(state->page_table_root_pa);
        kb_debug_puts(" trap_base=");
        kb_debug_hex64(state->trap_base);
        kb_debug_puts(" stack_top=");
        kb_debug_hex64(state->boot_stack_top);
        kb_debug_puts("\n");
    }

    kb_debug_puts("TEST: fdt=");
    kb_debug_hex64((uint64_t)(uintptr_t)info->fdt);
    kb_debug_puts(" fdt_size=");
    kb_debug_hex64(info->fdt_size);
    kb_debug_puts(" memory=");
    kb_debug_hex64(info->memory_region_count);
    kb_debug_puts(" cpus=");
    kb_debug_hex64(info->cpu_count);
    kb_debug_puts(" boot_cpu=");
    kb_debug_hex64(info->boot_cpu_id);
    kb_debug_puts("\n");

    if (info->fdt != NULL) {
        const volatile uint8_t *f = (const volatile uint8_t *)info->fdt;
        kb_debug_puts("TEST: fdt_magic=");
        kb_debug_hex64(((uint64_t)f[0] << 24) | ((uint64_t)f[1] << 16) |
                       ((uint64_t)f[2] << 8) | (uint64_t)f[3]);
        kb_debug_puts("\n");
    }
    for (i = 0U; i < info->memory_region_count; i++) {
        kb_debug_puts("TEST: mem base=");
        kb_debug_hex64(info->memory_regions[i].base);
        kb_debug_puts(" size=");
        kb_debug_hex64(info->memory_regions[i].size);
        kb_debug_puts(" type=");
        kb_debug_hex64(info->memory_regions[i].type);
        kb_debug_puts("\n");
    }
    for (i = 0U; i < info->cpu_count; i++) {
        kb_debug_puts("TEST: cpu id=");
        kb_debug_hex64(info->cpus[i].id);
        kb_debug_puts(" hwid=");
        kb_debug_hex64(info->cpus[i].hardware_id);
        kb_debug_puts(" flags=");
        kb_debug_hex64(info->cpus[i].flags);
        kb_debug_puts("\n");
    }
    if (info->cmdline != NULL) {
        kb_debug_puts("TEST: cmdline=");
        kb_debug_puts(info->cmdline);
        kb_debug_puts("\n");
    }

    if (info->cpu_count > 1U) {
        enum kb_status status = kb_cpu_start(
            1U, (uintptr_t)&ap_stack[sizeof(ap_stack)], ap_entry, NULL);
        kb_debug_puts("TEST: cpu_start status=");
        kb_debug_hex64(status);
        kb_debug_puts("\n");
        if (status == KB_OK) {
            for (uint32_t spin = 0U; spin < 200000000U && ap_online == 0U;
                 spin++)
                __asm__ volatile("nop");
            kb_debug_puts("TEST: ap_online=");
            kb_debug_hex64(ap_online);
            kb_debug_puts("\n");
            if (ap_online == 0U) {
                kb_debug_puts("TEST: FAIL ap timeout\n");
                kb_system_poweroff();
            }
        } else {
            kb_debug_puts("TEST: FAIL cpu_start\n");
            kb_system_poweroff();
        }
    }

    kb_debug_puts("TEST: PASS\n");
    kb_system_poweroff();
    for (;;)
        __asm__ volatile("wfi");
}
