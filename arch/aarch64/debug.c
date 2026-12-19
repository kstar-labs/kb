/*
 * AArch64 早期调试输出封装。
 *
 * 具体串口由 platform profile 选择（PL011/8250），寄存器访问共享
 * platform/common/console.h。
 */

#include "kb/config.h"
#include "kb/debug.h"
#include "internal.h"
#include "../../platform/common/console.h"

#if KB_CONFIG_DEBUG

void kb_aarch64_debug_init(void)
{
    kb_console_init();
}

void kb_debug_putc(char c)
{
    if (c == '\n')
        kb_console_putc('\r');
    kb_console_putc(c);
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
