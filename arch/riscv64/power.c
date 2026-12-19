/*
 * kb RISC-V 64 系统复位/关机后端：SBI SRST。
 * 扩展不可用或调用失败时退化为 wfi 循环。
 */

#include "kb/kb.h"
#include "internal.h"

static NORETURN void kb_halt_forever(void)
{
    for (;;)
        __asm__ volatile("wfi");
}

NORETURN void kb_system_reset(void)
{
    if (kb_riscv64_sbi_srst_available() != 0U)
        (void)kb_riscv64_sbi_system_reset(KB_SBI_SRST_TYPE_COLD_REBOOT, 0U);
    kb_halt_forever();
}

NORETURN void kb_system_poweroff(void)
{
    if (kb_riscv64_sbi_srst_available() != 0U)
        (void)kb_riscv64_sbi_system_reset(KB_SBI_SRST_TYPE_SHUTDOWN, 0U);
    kb_halt_forever();
}
