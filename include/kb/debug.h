#ifndef KB_DEBUG_H
#define KB_DEBUG_H

#include "ktypes.h"

/*
 * 最早期调试输出接口。
 *
 * 在 QEMU x86_64 原型中，它直接写 COM1，不依赖 kt-demo 的 console 或
 * 中断。哪些实现被编译由 KB_CONFIG_DEBUG 控制；关闭时这些函数为空操作。
 */
void kb_debug_putc(char c);
void kb_debug_puts(const char *s);
void kb_debug_hex64(uint64_t value);

#endif /* KB_DEBUG_H */
