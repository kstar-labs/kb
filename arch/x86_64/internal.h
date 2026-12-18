#ifndef KB_X86_64_INTERNAL_H
#define KB_X86_64_INTERNAL_H

/*
 * x86_64 架构内部常量与私有接口。
 * 这个头文件同时被 C 和汇编（.S）包含，常量部分必须保持 preprocessor-only。
 */

#define KB_X86_64_AP_TRAMPOLINE_PHYS      0x00007000U
#define KB_X86_64_AP_TRAMPOLINE_MAX_SIZE  0x00000F00U
#define KB_X86_64_AP_TRAMPOLINE_VECTOR    (KB_X86_64_AP_TRAMPOLINE_PHYS >> 12)
/* 4 KiB 页顶部的 mailbox；trampoline 只能使用 0x7000..0x7EFF。 */
#define KB_X86_64_AP_MAILBOX_PHYS         0x00007F00U

#define KB_X86_64_AP_MAILBOX_STACK_TOP_OFF 0U
#define KB_X86_64_AP_MAILBOX_CPU_ID_OFF    8U
#define KB_X86_64_AP_MAILBOX_ENTRY_OFF     16U
#define KB_X86_64_AP_MAILBOX_ARG_OFF       24U

#define KB_X86_64_LAPIC_BASE 0xFEE00000U

#define KB_X86_64_COM1_BASE 0x3F8U

#ifndef __ASSEMBLER__

#include "kb/kb.h"

struct kb_x86_64_ap_mailbox {
    uint64_t stack_top;
    uint32_t cpu_id;
    uint32_t reserved;
    uintptr_t entry;
    uintptr_t arg;
};

STATIC_ASSERT(offsetof(struct kb_x86_64_ap_mailbox, stack_top) ==
                  KB_X86_64_AP_MAILBOX_STACK_TOP_OFF,
              "AP mailbox stack_top offset");
STATIC_ASSERT(offsetof(struct kb_x86_64_ap_mailbox, cpu_id) ==
                  KB_X86_64_AP_MAILBOX_CPU_ID_OFF,
              "AP mailbox cpu_id offset");
STATIC_ASSERT(offsetof(struct kb_x86_64_ap_mailbox, entry) ==
                  KB_X86_64_AP_MAILBOX_ENTRY_OFF,
              "AP mailbox entry offset");
STATIC_ASSERT(offsetof(struct kb_x86_64_ap_mailbox, arg) ==
                  KB_X86_64_AP_MAILBOX_ARG_OFF,
              "AP mailbox arg offset");

NORETURN void kb_x86_64_bootstrap(uint32_t magic, uint32_t info_phys);
NORETURN void kb_x86_64_ap_boot(uint32_t cpu_id, kb_cpu_entry_fn entry,
                                void *arg);
void kb_x86_64_debug_init(void);

const struct kb_boot_info *kb_x86_64_boot_info(void);

#endif /* !__ASSEMBLER__ */

#endif /* KB_X86_64_INTERNAL_H */
