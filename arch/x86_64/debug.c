/*
 * x86_64 QEMU 早期 COM1 调试后端。
 *
 * 这个后端故意不依赖 kt-demo 的 serial/console：它在栈可用之后、正常
 * 驱动初始化之前就可以输出，便于定位最早的启动问题。
 */

#include "kb/config.h"
#include "kb/debug.h"
#include "internal.h"
#include "../../platform/common/platform.h"
#include "io.h"

#if KB_CONFIG_DEBUG

#define KB_COM1_THR 0U
#define KB_COM1_IER 1U
#define KB_COM1_FCR 2U
#define KB_COM1_LCR 3U
#define KB_COM1_MCR 4U
#define KB_COM1_LSR 5U

#define KB_COM1_LCR_DLAB 0x80U
#define KB_COM1_LCR_8N1  0x03U
#define KB_COM1_FCR_14   0xC7U
#define KB_COM1_MCR_OP   0x0BU
#define KB_COM1_LSR_THRE 0x20U


static uint16_t kb_com1_base(void)
{
    const struct kb_platform_desc *platform = kb_platform_desc();

    if (platform == NULL ||
        platform->console_kind != KB_PLATFORM_CONSOLE_COM1)
        return 0U;
    return (uint16_t)platform->console_base;
}

static void kb_com1_wait_tx_empty(uint16_t base)
{
    /* 有界等待：调试串口缺失时也不能把启动本身挂死。 */
    for (uint32_t spin = 0U; spin < 1000000U; spin++) {
        if ((kb_inb((uint16_t)(base + KB_COM1_LSR)) &
             KB_COM1_LSR_THRE) != 0U)
            break;
    }
}

void kb_x86_64_debug_init(void)
{
    uint16_t base = kb_com1_base();

    if (base == 0U)
        return;
    kb_outb((uint16_t)(base + KB_COM1_IER), 0x00U);
    kb_outb((uint16_t)(base + KB_COM1_LCR), KB_COM1_LCR_DLAB);
    kb_outb((uint16_t)(base + 0U), 0x01U);
    kb_outb((uint16_t)(base + 1U), 0x00U);
    kb_outb((uint16_t)(base + KB_COM1_LCR), KB_COM1_LCR_8N1);
    kb_outb((uint16_t)(base + KB_COM1_FCR), KB_COM1_FCR_14);
    kb_outb((uint16_t)(base + KB_COM1_MCR), KB_COM1_MCR_OP);
}

static void kb_com1_put_raw(char c)
{
    uint16_t base = kb_com1_base();

    if (base == 0U)
        return;
    kb_com1_wait_tx_empty(base);
    kb_outb((uint16_t)(base + KB_COM1_THR), (uint8_t)c);
}

void kb_debug_putc(char c)
{
    if (c == '\n')
        kb_com1_put_raw('\r');
    kb_com1_put_raw(c);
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

void kb_x86_64_debug_init(void)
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