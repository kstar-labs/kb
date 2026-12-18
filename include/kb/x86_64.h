#ifndef KB_X86_64_H
#define KB_X86_64_H

#include "ktypes.h"

#define KB_X86_64_GDT_ENTRIES  8U
#define KB_X86_64_PML4_ENTRIES 512U

/*
 * x86_64 初始引导环境。payload 的早期内核可以继续使用这些结构，
 * 直到安装自己的 GDT/页表；后续版本会逐步把资源所有权交给 payload。
 */
extern uint64_t kb_x86_64_boot_gdt[KB_X86_64_GDT_ENTRIES];
extern uint64_t kb_x86_64_boot_pml4[KB_X86_64_PML4_ENTRIES];
extern uint8_t kb_x86_64_boot_stack_bottom[];
extern uint8_t kb_x86_64_boot_stack_top[];

struct kb_x86_64_boot_state {
    uint64_t *gdt;
    uint64_t *pml4;
    uintptr_t stack_top;
};

#endif /* KB_X86_64_H */
