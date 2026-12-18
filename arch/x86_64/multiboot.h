#ifndef KB_X86_64_MULTIBOOT_H
#define KB_X86_64_MULTIBOOT_H

#include "kb/kb.h"
#include "kb/config.h"

/*
 * Multiboot1 协议中 kb x86_64 构造 boot info 所需的最小字段。
 * 不做通用 Multiboot 解析器；只消费启动所需的 memory、cmdline 和 loader name。
 */
#define KB_MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002U

#define KB_MULTIBOOT_INFO_MEMORY           (1U << 0)
#define KB_MULTIBOOT_INFO_CMDLINE          (1U << 2)
#define KB_MULTIBOOT_INFO_MEM_MAP          (1U << 6)
#define KB_MULTIBOOT_INFO_BOOT_LOADER_NAME (1U << 9)

struct kb_multiboot_info {
    uint32_t flags;
    uint32_t mem_lower;
    uint32_t mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count;
    uint32_t mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length;
    uint32_t mmap_addr;
    uint32_t drives_length;
    uint32_t drives_addr;
    uint32_t config_table;
    uint32_t boot_loader_name;
    uint32_t apm_table;
    uint32_t vbe_control_info;
    uint32_t vbe_mode_info;
    uint16_t vbe_mode;
    uint16_t vbe_interface_seg;
    uint16_t vbe_interface_off;
    uint16_t vbe_interface_len;
} PACKED;

struct kb_multiboot_mmap_entry {
    uint32_t size;
    uint64_t base_addr;
    uint64_t length;
    uint32_t type;
} PACKED;

#endif /* KB_X86_64_MULTIBOOT_H */
