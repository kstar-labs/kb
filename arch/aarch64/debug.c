/*
 * AArch64 早期调试输出。
 *
 * 具体串口由 platform profile 选择：QEMU virt 使用 PL011，RK3588 等
 * DesignWare UART 平台使用 8250/DW8250 兼容后端。kb 不解析 DTS，
 * console kind/基址/reg-shift 都来自 platform descriptor。
 */

#include "kb/config.h"
#include "kb/debug.h"
#include "internal.h"
#include "../../platform/common/platform.h"

#if KB_CONFIG_DEBUG

#define KB_PL011_DR    0x00U
#define KB_PL011_FR    0x18U
#define KB_PL011_LCR_H 0x2CU
#define KB_PL011_CR    0x30U
#define KB_PL011_IMSC  0x38U
#define KB_PL011_ICR   0x44U

#define KB_PL011_FR_TXFF (1U << 5)

#define KB_UART8250_RBR 0U
#define KB_UART8250_IER 1U
#define KB_UART8250_FCR 2U
#define KB_UART8250_LCR 3U
#define KB_UART8250_LSR 5U
#define KB_UART8250_LSR_THRE (1U << 5)

static volatile uint32_t *kb_pl011_reg(uint32_t offset)
{
    const struct kb_platform_desc *platform = kb_platform_desc();

    return (volatile uint32_t *)(uintptr_t)(platform->console_base + offset);
}

static volatile uint8_t *kb_8250_reg(uint32_t offset)
{
    const struct kb_platform_desc *platform = kb_platform_desc();
    uint32_t shift = platform->console_reg_shift;

    if (shift > 4U)
        shift = 4U;
    return (volatile uint8_t *)(uintptr_t)(platform->console_base +
                                           ((uintptr_t)offset << shift));
}

void kb_aarch64_debug_init(void)
{
    const struct kb_platform_desc *platform = kb_platform_desc();

    if (platform->console_kind == KB_PLATFORM_CONSOLE_PL011) {
        *kb_pl011_reg(KB_PL011_CR) = 0U;
        *kb_pl011_reg(KB_PL011_IMSC) = 0U;
        *kb_pl011_reg(KB_PL011_ICR) = 0x7FFU;
        *kb_pl011_reg(KB_PL011_LCR_H) = 0x70U; /* 8N1, FIFO enabled */
        (void)*kb_pl011_reg(KB_PL011_FR);
        *kb_pl011_reg(KB_PL011_CR) = 0x301U; /* UARTEN | TXE | RXE */
    } else if (platform->console_kind == KB_PLATFORM_CONSOLE_8250) {
        *kb_8250_reg(KB_UART8250_IER) = 0U;
        *kb_8250_reg(KB_UART8250_LCR) = 0x03U; /* 8N1, DLAB off */
        *kb_8250_reg(KB_UART8250_FCR) = 0x07U; /* FIFO enable/clear */
        (void)*kb_8250_reg(KB_UART8250_LSR);
    }
}

static void kb_pl011_wait_tx(void)
{
    /* 有界等待：调试串口缺失时也不能把启动本身挂死。 */
    for (uint32_t spin = 0U; spin < 1000000U; spin++) {
        if ((*kb_pl011_reg(KB_PL011_FR) & KB_PL011_FR_TXFF) == 0U)
            break;
    }
}

static void kb_pl011_put_raw(char c)
{
    kb_pl011_wait_tx();
    *kb_pl011_reg(KB_PL011_DR) = (uint32_t)(uint8_t)c;
}

static void kb_8250_wait_tx(void)
{
    for (uint32_t spin = 0U; spin < 1000000U; spin++) {
        if ((*kb_8250_reg(KB_UART8250_LSR) & KB_UART8250_LSR_THRE) != 0U)
            break;
    }
}

static void kb_8250_put_raw(char c)
{
    kb_8250_wait_tx();
    *kb_8250_reg(KB_UART8250_RBR) = (uint8_t)c;
}

void kb_debug_putc(char c)
{
    const struct kb_platform_desc *platform = kb_platform_desc();

    if (platform->console_kind == KB_PLATFORM_CONSOLE_PL011) {
        if (c == '\n')
            kb_pl011_put_raw('\r');
        kb_pl011_put_raw(c);
    } else if (platform->console_kind == KB_PLATFORM_CONSOLE_8250) {
        if (c == '\n')
            kb_8250_put_raw('\r');
        kb_8250_put_raw(c);
    }
}

void kb_debug_puts(const char *s)
{
    if (s == NULL)
        return;
    while (*s != '\0')
        kb_debug_putc(*s++);
}

void kb_debug_hex64(uint64_t value)
{
    static const char digits[] = "0123456789abcdef";
    char buf[18];
    uint32_t pos = 0U;

    buf[pos++] = '0';
    buf[pos++] = 'x';
    for (uint32_t shift = 60U;; shift -= 4U) {
        buf[pos++] = digits[(value >> shift) & 0xFU];
        if (shift == 0U)
            break;
    }
    for (uint32_t i = 0U; i < pos; i++)
        kb_debug_putc(buf[i]);
}

#else

void kb_aarch64_debug_init(void)
{
}

void kb_debug_putc(char c)
{
    (void)c;
}

void kb_debug_puts(const char *s)
{
    (void)s;
}

void kb_debug_hex64(uint64_t value)
{
    (void)value;
}

#endif
