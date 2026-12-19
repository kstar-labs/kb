/*
 * kb AArch64 系统复位/关机后端：通过 PSCI SYSTEM_OFF / SYSTEM_RESET。
 * 没有 PSCI 或调用返回时退化为 wfe 循环。
 */

#include "kb/kb.h"
#include "internal.h"

static NORETURN void kb_halt_forever(void)
{
    for (;;)
        __asm__ volatile("wfe");
}

NORETURN void kb_system_reset(void)
{
    if (kb_aarch64_psci_method() != KB_AARCH64_PSCI_NONE)
        (void)kb_aarch64_psci_system_reset();
    kb_halt_forever();
}

NORETURN void kb_system_poweroff(void)
{
    if (kb_aarch64_psci_method() != KB_AARCH64_PSCI_NONE)
        (void)kb_aarch64_psci_system_off();
    kb_halt_forever();
}
