/*
 * kb x86_64 QEMU 系统复位/关机后端。
 *
 * 当前 x86_64 目标是 QEMU q35，因此使用 QEMU 暴露的 ACPI/传统端口；
 * 不解析 ACPI DSDT，也不实现真实板卡的 PMIC/EC 电源管理。
 */

#include "kb/kb.h"
#include "internal.h"

static inline void kb_outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t kb_inb(uint16_t port)
{
    uint8_t value;

    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void kb_outw(uint16_t port, uint16_t value)
{
    __asm__ volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

static NORETURN void kb_halt_forever(void)
{
    for (;;)
        __asm__ volatile("cli; hlt");
}

NORETURN void kb_system_reset(void)
{
    __asm__ volatile("cli");

    /* 请先清空 8042 输入缓冲区，再通过键盘控制器触发 pulse reset。 */
    for (uint32_t i = 0U; i < 100000U; i++) {
        if ((kb_inb(0x64U) & 0x02U) == 0U)
            break;
    }
    kb_outb(0x64U, 0xFEU);
    kb_halt_forever();
}

NORETURN void kb_system_poweroff(void)
{
    __asm__ volatile("cli");

    /* QEMU q35 常用 ACPI S5 入口；保留更老的 QEMU 兼容写入顺序。 */
    kb_outw(0x604U, 0x2000U);
    kb_outw(0xB004U, 0x2000U);
    kb_outw(0x4004U, 0x3400U);
    kb_halt_forever();
}
