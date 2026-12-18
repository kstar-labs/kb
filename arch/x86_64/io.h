#ifndef KB_X86_64_IO_H
#define KB_X86_64_IO_H

#include "ktypes.h"

/*
 * x86_64 最早期端口 I/O。
 * 只在 ring0 的最早期 C 代码中使用；不依赖 libc 或内核驱动框架。
 */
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

#endif /* KB_X86_64_IO_H */
