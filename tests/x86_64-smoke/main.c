#define KB_IMPLEMENTATION
#include "kb.h"

#define X86_LAPIC_SVR 0xFEE000F0U

static uint8_t ap_stack[16384] ALIGNED(16);
static volatile uint32_t ap_online;

static void ap_entry(uint32_t cpu_id, void *arg)
{
    (void)arg;
    kb_debug_puts("TEST: AP online cpu=");
    kb_debug_hex64(cpu_id);
    kb_debug_puts("\n");
    ap_online = cpu_id + 1U;
    __asm__ volatile("mfence" ::: "memory");
    for (;;)
        __asm__ volatile("cli; hlt");
}

void kb_payload_entry(const struct kb_boot_info *info)
{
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

    kb_debug_puts("TEST: platform=");
    kb_debug_puts(info->platform_name != NULL ? info->platform_name : "(null)");
    kb_debug_puts(" memory=");
    kb_debug_hex64(info->memory_region_count);
    kb_debug_puts(" cpus=");
    kb_debug_hex64(info->cpu_count);
    kb_debug_puts(" boot_cpu=");
    kb_debug_hex64(info->boot_cpu_id);
    kb_debug_puts("\n");
    if (info->bootloader_name != NULL) {
        kb_debug_puts("TEST: bootloader=");
        kb_debug_puts(info->bootloader_name);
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

    if (info->cpu_count > 1U) {
        enum kb_status status;

        /* kb_cpu_start() 要求 BSP 的本地 APIC 已使能（SVR enable）。 */
        *(volatile uint32_t *)(uintptr_t)X86_LAPIC_SVR = 0x1FFU;
        status = kb_cpu_start(1U, (uintptr_t)&ap_stack[sizeof(ap_stack)],
                              ap_entry, NULL);
        kb_debug_puts("TEST: cpu_start status=");
        kb_debug_hex64(status);
        kb_debug_puts("\n");
        if (status == KB_OK) {
            for (uint32_t spin = 0U; spin < 200000000U && ap_online == 0U;
                 spin++)
                __asm__ volatile("pause");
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
        __asm__ volatile("cli; hlt");
}
