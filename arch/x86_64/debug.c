/*
 * x86_64 QEMU 早期 COM1 调试后端。
 *
 * 这个后端故意不依赖 kt-demo 的 serial/console：它在栈可用之后、正常
 * 驱动初始化之前就可以输出，便于定位最早的启动问题。
 */

#include "kb/config.h"
#include "kb/debug.h"
#include "internal.h"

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

static void kb_com1_wait_tx_empty(void)
{
    /* 有界等待：调试串口缺失时也不能把启动本身挂死。 */
    for (uint32_t spin = 0U; spin < 1000000U; spin++) {
        if ((kb_inb(KB_X86_64_COM1_BASE + KB_COM1_LSR) &
             KB_COM1_LSR_THRE) != 0U)
            break;
    }
}

void kb_x86_64_debug_init(void)
{
    kb_outb(KB_X86_64_COM1_BASE + KB_COM1_IER, 0x00U);
    kb_outb(KB_X86_64_COM1_BASE + KB_COM1_LCR, KB_COM1_LCR_DLAB);
    kb_outb(KB_X86_64_COM1_BASE + 0U, 0x01U);
    kb_outb(KB_X86_64_COM1_BASE + 1U, 0x00U);
    kb_outb(KB_X86_64_COM1_BASE + KB_COM1_LCR, KB_COM1_LCR_8N1);
    kb_outb(KB_X86_64_COM1_BASE + KB_COM1_FCR, KB_COM1_FCR_14);
    kb_outb(KB_X86_64_COM1_BASE + KB_COM1_MCR, KB_COM1_MCR_OP);
}

static void kb_com1_put_raw(char c)
{
    kb_com1_wait_tx_empty();
    kb_outb(KB_X86_64_COM1_BASE + KB_COM1_THR, (uint8_t)c);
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
