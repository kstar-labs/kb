/*
 * AArch64 QEMU virt PL011 早期调试后端。
 *
 * 这个后端不依赖 payload 的 console 或中断；串口基址由
 * KB_CONFIG_AARCH64_DEBUG_UART_BASE 指定，默认 QEMU virt 的 0x09000000。
 * 在 MMU 打开前后都使用物理基址（低地址恒等映射始终存在）。
 */

#include "kb/config.h"
#include "kb/debug.h"
#include "internal.h"

#if KB_CONFIG_DEBUG

#define KB_PL011_DR    0x00U
#define KB_PL011_FR    0x18U
#define KB_PL011_LCR_H 0x2CU
#define KB_PL011_CR    0x30U
#define KB_PL011_IMSC  0x38U
#define KB_PL011_ICR   0x44U

#define KB_PL011_FR_TXFF (1U << 5)
#define KB_PL011_FR_BUSY (1U << 3)

static volatile uint32_t *kb_pl011_reg(uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(KB_CONFIG_AARCH64_DEBUG_UART_BASE +
                                           offset);
}

void kb_aarch64_debug_init(void)
{
    *kb_pl011_reg(KB_PL011_CR) = 0U;
    *kb_pl011_reg(KB_PL011_IMSC) = 0U;
    *kb_pl011_reg(KB_PL011_ICR) = 0x7FFU;
    *kb_pl011_reg(KB_PL011_LCR_H) = 0x70U; /* 8N1, FIFO enabled */
    (void)*kb_pl011_reg(KB_PL011_FR);
    *kb_pl011_reg(KB_PL011_CR) = 0x301U; /* UARTEN | TXE | RXE */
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

void kb_debug_putc(char c)
{
    if (c == '\n')
        kb_pl011_put_raw('\r');
    kb_pl011_put_raw(c);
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
