/*
 * kb AArch64 AP 启动后端：通过 PSCI CPU_ON 启动 AP。
 *
 * mailbox 位于 kb 的 BSS 中，PSCI context_id 传入 mailbox 的物理地址。
 * AP 入口在 MMU 打开前读取 mailbox 中的逻辑 CPU 编号来选早期栈，MMU
 * 打开后切到调用方提供的 stack_top，再调用 entry(cpu_id, arg)。
 * 与 x86 一致，一次只应启动一个 AP，并在它报告 online 后再启动下一个。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "internal.h"

#define KB_AARCH64_PSCI_SUCCESS       0
#define KB_AARCH64_PSCI_NOT_SUPPORTED (-1)
#define KB_AARCH64_PSCI_INVALID_PARAMS (-2)
#define KB_AARCH64_PSCI_DENIED        (-3)
#define KB_AARCH64_PSCI_ALREADY_ON    (-4)
#define KB_AARCH64_PSCI_ON_PENDING    (-5)
#define KB_AARCH64_PSCI_INTERNAL_FAILURE (-6)

static struct kb_aarch64_ap_mailbox kb_aarch64_ap_mailbox;

static uintptr_t kb_aarch64_ap_entry_pa(void)
{
    uintptr_t value;

    __asm__ volatile("ldr %0, =__kb_pa_ap_entry" : "=r"(value));
    return value;
}

enum kb_status kb_cpu_start(uint32_t cpu_id, uintptr_t stack_top,
                            kb_cpu_entry_fn entry, void *arg)
{
    const struct kb_boot_info *boot = kb_aarch64_boot_info();
    uint64_t mailbox_pa;
    int64_t result;

    if (boot->magic != KB_BOOT_INFO_MAGIC || boot->cpus == NULL ||
        cpu_id == 0U || cpu_id >= boot->cpu_count || stack_top == 0U ||
        entry == NULL)
        return KB_ERR_ARGUMENT;

    if (kb_aarch64_psci_method() == KB_AARCH64_PSCI_NONE)
        return KB_ERR_UNSUPPORTED;

    kb_aarch64_ap_mailbox.stack_top = (uint64_t)stack_top;
    kb_aarch64_ap_mailbox.cpu_id = cpu_id;
    kb_aarch64_ap_mailbox.reserved = 0U;
    kb_aarch64_ap_mailbox.entry = (uintptr_t)entry;
    kb_aarch64_ap_mailbox.arg = (uintptr_t)arg;
    __asm__ volatile("dmb ish" ::: "memory");

    mailbox_pa = (uint64_t)(uintptr_t)&kb_aarch64_ap_mailbox -
                 (uint64_t)(uintptr_t)__kb_vma_offset;

    result = kb_aarch64_psci_cpu_on(boot->cpus[cpu_id].hardware_id,
                                    (uint64_t)kb_aarch64_ap_entry_pa(),
                                    mailbox_pa);
    switch (result) {
    case KB_AARCH64_PSCI_SUCCESS:
    case KB_AARCH64_PSCI_ALREADY_ON:
    case KB_AARCH64_PSCI_ON_PENDING:
        return KB_OK;
    case KB_AARCH64_PSCI_INVALID_PARAMS:
        return KB_ERR_ARGUMENT;
    case KB_AARCH64_PSCI_NOT_SUPPORTED:
    case KB_AARCH64_PSCI_DENIED:
        return KB_ERR_UNSUPPORTED;
    case KB_AARCH64_PSCI_INTERNAL_FAILURE:
        return KB_ERR_RESOURCE;
    default:
        return KB_ERR_UNSUPPORTED;
    }
}

NORETURN void kb_aarch64_ap_main(uint32_t cpu_id, kb_cpu_entry_fn entry,
                                 void *arg)
{
    if (entry != NULL)
        entry(cpu_id, arg);

    for (;;)
        __asm__ volatile("wfe");
}
