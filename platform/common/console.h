#ifndef KB_PLATFORM_CONSOLE_H
#define KB_PLATFORM_CONSOLE_H

/*
 * 早期调试串口的 MMIO 后端（PL011 / 8250/DW8250）。
 *
 * console_kind、基址和 reg-shift 来自 platform profile；AArch64 和 RISC-V
 * 共用这份实现，x86_64 的 COM1 使用端口 I/O，保留在 arch/x86_64/。
 */

#include "kb/config.h"

#if KB_CONFIG_DEBUG

#include "platform.h"

static inline volatile uint32_t *kb_console_pl011_reg(uint32_t offset)
{
    const struct kb_platform_desc *platform = kb_platform_desc();

    return (volatile uint32_t *)(uintptr_t)(platform->console_base + offset);
}

static inline volatile uint8_t *kb_console_8250_reg(uint32_t offset)
{
    const struct kb_platform_desc *platform = kb_platform_desc();
    uint32_t shift = platform->console_reg_shift;

    if (shift > 4U)
        shift = 4U;
    return (volatile uint8_t *)(uintptr_t)(platform->console_base +
                                           ((uintptr_t)offset << shift));
}

static inline void kb_console_init(void)
{
    const struct kb_platform_desc *platform = kb_platform_desc();

    if (platform->console_kind == KB_PLATFORM_CONSOLE_PL011) {
        *kb_console_pl011_reg(0x30U) = 0U;    /* CR */
        *kb_console_pl011_reg(0x38U) = 0U;    /* IMSC */
        *kb_console_pl011_reg(0x44U) = 0x7FFU;/* ICR */
        *kb_console_pl011_reg(0x2CU) = 0x70U; /* LCR_H: 8N1, FIFO */
        (void)*kb_console_pl011_reg(0x18U);   /* FR */
        *kb_console_pl011_reg(0x30U) = 0x301U;/* UARTEN | TXE | RXE */
    } else if (platform->console_kind == KB_PLATFORM_CONSOLE_8250) {
        *kb_console_8250_reg(1U) = 0U;        /* IER */
        *kb_console_8250_reg(3U) = 0x03U;     /* LCR: 8N1, DLAB off */
        *kb_console_8250_reg(2U) = 0x07U;     /* FCR: FIFO enable/clear */
        (void)*kb_console_8250_reg(5U);       /* LSR */
    }
}

static inline void kb_console_pl011_wait(void)
{
    for (uint32_t spin = 0U; spin < 1000000U; spin++) {
        if ((*kb_console_pl011_reg(0x18U) & (1U << 5)) == 0U) /* TXFF */
            break;
    }
}

static inline void kb_console_8250_wait(void)
{
    for (uint32_t spin = 0U; spin < 1000000U; spin++) {
        if ((*kb_console_8250_reg(5U) & (1U << 5)) != 0U) /* THRE */
            break;
    }
}

static inline void kb_console_putc(char c)
{
    const struct kb_platform_desc *platform = kb_platform_desc();

    if (platform->console_kind == KB_PLATFORM_CONSOLE_PL011) {
        kb_console_pl011_wait();
        *kb_console_pl011_reg(0U) = (uint32_t)(uint8_t)c; /* DR */
    } else if (platform->console_kind == KB_PLATFORM_CONSOLE_8250) {
        kb_console_8250_wait();
        *kb_console_8250_reg(0U) = (uint8_t)c; /* THR */
    }
}

#endif /* KB_CONFIG_DEBUG */

#endif /* KB_PLATFORM_CONSOLE_H */
