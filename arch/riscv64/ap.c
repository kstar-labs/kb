/*
 * kb RISC-V 64 AP 启动后端：SBI HSM hart_start。
 *
 * mailbox 位于 kb 的 BSS 中，SBI opaque 传入 mailbox 物理地址。AP 入口在
 * MMU 打开前读取 mailbox 里的逻辑 CPU 编号选早期栈，MMU 打开后切到调用方
 * 提供的 stack_top，再调用 entry(cpu_id, arg)。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "internal.h"

static struct kb_riscv64_ap_mailbox kb_riscv64_ap_mailbox;

enum kb_status kb_cpu_start(uint32_t cpu_id, uintptr_t stack_top,
                            kb_cpu_entry_fn entry, void *arg)
{
    const struct kb_boot_info *boot = kb_riscv64_boot_info();
    uint64_t mailbox_pa;
    int64_t result;

    if (boot->magic != KB_BOOT_INFO_MAGIC || boot->cpus == NULL ||
        cpu_id == 0U || cpu_id >= boot->cpu_count || stack_top == 0U ||
        entry == NULL)
        return KB_ERR_ARGUMENT;

    if (kb_riscv64_sbi_hsm_available() == 0U)
        return KB_ERR_UNSUPPORTED;

    kb_riscv64_ap_mailbox.stack_top = (uint64_t)stack_top;
    kb_riscv64_ap_mailbox.cpu_id = cpu_id;
    kb_riscv64_ap_mailbox.reserved = 0U;
    kb_riscv64_ap_mailbox.entry = (uintptr_t)entry;
    kb_riscv64_ap_mailbox.arg = (uintptr_t)arg;
    __asm__ volatile("fence rw, rw" ::: "memory");

    mailbox_pa = (uint64_t)(uintptr_t)&kb_riscv64_ap_mailbox -
                 kb_riscv64_vma_offset();

    result = kb_riscv64_sbi_hart_start(boot->cpus[cpu_id].hardware_id,
                                       (uint64_t)kb_riscv64_ap_entry_pa(),
                                       mailbox_pa);
    switch (result) {
    case KB_SBI_SUCCESS:
    case KB_SBI_ERR_ALREADY_AVAILABLE:
        return KB_OK;
    case KB_SBI_ERR_INVALID_PARAM:
        return KB_ERR_ARGUMENT;
    case KB_SBI_ERR_NOT_SUPPORTED:
    case KB_SBI_ERR_DENIED:
        return KB_ERR_UNSUPPORTED;
    default:
        return KB_ERR_RESOURCE;
    }
}

NORETURN void kb_riscv64_ap_main(uint32_t cpu_id, kb_cpu_entry_fn entry,
                                 void *arg)
{
    if (entry != NULL)
        entry(cpu_id, arg);

    for (;;)
        __asm__ volatile("wfi");
}
