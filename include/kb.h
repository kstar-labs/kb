#ifndef KB_H
#define KB_H

#include "ktypes.h"

/*
 * kb - 单头早期启动库（当前实现：x86_64 / QEMU q35 / Multiboot1）。
 *
 * 普通内核代码直接 #include "kb.h" 取得 API 和 boot info 类型。
 * 恰好一个 C 翻译单元定义 KB_IMPLEMENTATION 后再 include 本文件，
 * 由它生成全部 C 实现和 x86_64 启动内联汇编。
 *
 * 内核链接布局仍由 payload 的 linker script 决定：其中必须保留
 * boot 入口段在映像开头、定义 Multiboot 头使用的边界符号，并保留
 * AP trampoline 段和启动栈。
 */

/* ------------------------------------------------------------------------- */
/* 编译期配置                                                                 */
/* ------------------------------------------------------------------------- */

#ifndef KB_CONFIG_DEBUG
#define KB_CONFIG_DEBUG 0
#endif

#ifndef KB_CONFIG_CPU_COUNT
#define KB_CONFIG_CPU_COUNT 1U
#endif

#if KB_CONFIG_CPU_COUNT < 1
#error "KB_CONFIG_CPU_COUNT must be at least 1"
#endif

#ifndef KB_CONFIG_MAX_MEMORY_REGIONS
#define KB_CONFIG_MAX_MEMORY_REGIONS 32U
#endif

/*
 * KB_CONFIG_DEBUG=1 时，x86_64 入口汇编在 32 位入口后和进入长模式后
 * 分别输出原始心跳 K / L，随后 C 代码输出可读的 boot info 摘要。心跳
 * 用于定位连 C 都还没有运行到的启动问题。
 */

/* ------------------------------------------------------------------------- */
/* 公共类型                                                                  */
/* ------------------------------------------------------------------------- */

#define KB_BOOT_INFO_MAGIC   0x4B424F4FU /* "KBOO" */
#define KB_BOOT_INFO_VERSION 1U

enum kb_arch {
    KB_ARCH_UNKNOWN = 0,
    KB_ARCH_X86_64 = 1,
    KB_ARCH_AARCH64 = 2,
    KB_ARCH_RISCV64 = 3
};

enum kb_boot_protocol {
    KB_BOOT_PROTOCOL_UNKNOWN = 0,
    KB_BOOT_PROTOCOL_MULTIBOOT1 = 1
};

enum kb_virt_mode {
    KB_VIRT_NONE = 0,
    KB_VIRT_VHE = 1
};

enum kb_memory_type {
    KB_MEMORY_USABLE = 1,
    KB_MEMORY_RESERVED = 2,
    KB_MEMORY_ACPI_RECLAIM = 3,
    KB_MEMORY_ACPI_NVS = 4,
    KB_MEMORY_BAD = 5
};

#define KB_MEMORY_FLAG_NONE 0U
#define KB_CPU_FLAG_BOOT    (1U << 0)

#define KB_FEATURE_MMU  (1ULL << 0)
#define KB_FEATURE_SMP  (1ULL << 1)
#define KB_FEATURE_VHE  (1ULL << 2)
#define KB_FEATURE_FDT  (1ULL << 3)
#define KB_FEATURE_ACPI (1ULL << 4)

struct kb_memory_region {
    uint64_t base;
    uint64_t size;
    uint32_t type;
    uint32_t flags;
};

struct kb_cpu_info {
    uint32_t id;          /* 逻辑 CPU 编号 */
    uint32_t flags;
    uint64_t hardware_id; /* x86 APIC ID / AArch64 MPIDR / RISC-V hartid */
};

struct kb_boot_info {
    uint32_t magic;
    uint16_t version;
    uint16_t size;

    uint64_t features;
    uint32_t arch;
    uint32_t boot_protocol;
    uint32_t virt_mode;
    uint32_t boot_cpu_id;
    uint32_t cpu_count;
    uint32_t memory_region_count;

    const char *platform_name;
    const char *bootloader_name;
    const char *cmdline;

    const struct kb_memory_region *memory_regions;
    const struct kb_cpu_info *cpus;

    const void *fdt;
    uint64_t fdt_size;
    const void *acpi_rsdp;

    const void *firmware_data;
    uint64_t firmware_data_size;

    const void *arch_state;
};

enum kb_status {
    KB_OK = 0,
    KB_ERR_ARGUMENT = 1,
    KB_ERR_UNSUPPORTED = 2,
    KB_ERR_RESOURCE = 3
};

typedef void (*kb_cpu_entry_fn)(uint32_t cpu_id, void *arg);

NORETURN void kb_system_poweroff(void);
NORETURN void kb_system_reset(void);

/*
 * 启动一个 AP。调用者负责提供该 CPU 的早期栈顶和 C 入口；kb 保证 AP
 * 经过架构初始化后以 (cpu_id, arg) 调用 entry。返回只表示 INIT/SIPI
 * 已经发出，调用者仍需等待 CPU 自己报告 online。
 *
 * 当前 x86_64 实现要求 BSP 已初始化本地 APIC（SVR enable）；kb 只投递
 * INIT/SIPI，不接管内核的 LAPIC 中断、定时器或向量分配。一次只应启动
 * 一个 AP，并在它报告 online 后再启动下一个。
 */
enum kb_status kb_cpu_start(uint32_t cpu_id, uintptr_t stack_top,
                            kb_cpu_entry_fn entry, void *arg);

/* 最终 handoff：payload 必须定义这个符号，由 kb 在 boot info 构造后调用。 */
void kb_payload_entry(const struct kb_boot_info *info);

/* ------------------------------------------------------------------------- */
/* 早期调试                                                                  */
/* ------------------------------------------------------------------------- */

/* 编译期开关关闭时为空操作；不依赖 console、中断或格式化库。 */
void kb_debug_putc(char c);
void kb_debug_puts(const char *s);
void kb_debug_hex64(uint64_t value);

/* ------------------------------------------------------------------------- */
/* x86_64 初始引导资源                                                       */
/* ------------------------------------------------------------------------- */

#define KB_X86_64_GDT_ENTRIES  8U
#define KB_X86_64_PML4_ENTRIES 512U

/*
 * payload 的早期内核可以继续使用这些结构，直到安装自己的 GDT/页表。
 * 它们由本头文件生成的启动内联汇编定义。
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

/* ------------------------------------------------------------------------- */
/* 实现（只有定义 KB_IMPLEMENTATION 的翻译单元会编译这一部分）                */
/* ------------------------------------------------------------------------- */

#if defined(KB_IMPLEMENTATION)

#if !defined(__x86_64__)
#error "kb 0.1.0 only implements x86_64"
#endif

/*
 * x86_64 启动内联汇编。
 *
 * 第一部分（入口）：Multiboot header、32->64 位切换、初始 GDT/页表、
 * BSS 清零和调用 C 侧 kb_x86_64_bootstrap。
 * 第二部分（AP trampoline）：被复制到低地址，由 SIPI 以实模式进入。
 *
 * 这里必须严格遵守两个约束：
 *  1. 结束时恢复 .text 和 .code64，否则后续 C 代码会被放进 boot 段或
 *     按 16/32 位模式汇编；
 *  2. .text.boot/.data.boot/.text.ap_tramp 这些段彼此独立，由 payload
 *     的 linker script 用 KEEP 和入口布局显式保留。
 */
__asm__(
#if KB_CONFIG_DEBUG
    ".macro KB_EARLY_PUTCHAR ch\n"
    "    movw $0x3F8, %dx\n"
    "    movb $\\ch, %al\n"
    "    outb %al, %dx\n"
    ".endm\n"
#else
    ".macro KB_EARLY_PUTCHAR ch\n"
    ".endm\n"
#endif
    ".set KB_MB_MAGIC,       0x1BADB002\n"
    ".set KB_MB_FLAGS,       0x00010002 \n"
    ".set KB_MB_CHECKSUM,    -(KB_MB_MAGIC + KB_MB_FLAGS)\n"
    ".set KB_CR0_PE,         0x00000001\n"
    ".set KB_CR0_MP,         0x00000002\n"
    ".set KB_CR0_EM,         0x00000004\n"
    ".set KB_CR0_TS,         0x00000008\n"
    ".set KB_CR0_NE,         0x00000020\n"
    ".set KB_CR0_NW,         0x20000000\n"
    ".set KB_CR0_CD,         0x40000000\n"
    ".set KB_CR0_PG,         0x80000000\n"
    ".set KB_CR4_PAE,        0x00000020\n"
    ".set KB_EFER_MSR,       0xC0000080\n"
    ".set KB_EFER_LME,       0x00000100\n"
    /* 32 位入口：Multiboot header、初始 GDT 和 32/64 位切换。 */
    ".section .text.boot, \"ax\", @progbits\n"
    ".code32\n"
    ".balign 4\n"
    "kb_x86_64_multiboot_header:\n"
    "    .long KB_MB_MAGIC\n"
    "    .long KB_MB_FLAGS\n"
    "    .long KB_MB_CHECKSUM\n"
    "    .long kb_x86_64_multiboot_header\n"
    "    .long _skernel\n"
    "    .long _edata\n"
    "    .long _ebss\n"
    "    .long _start\n"
    ".globl _start\n"
    ".type _start, @function\n"
    "_start:\n"
    "    cli\n"
    "    movl %eax, kb_x86_64_saved_magic\n"
    "    movl %ebx, kb_x86_64_saved_info\n"
    "    lgdt kb_x86_64_boot_gdtr32\n"
    "    movw $0x18, %ax\n"
    "    movw %ax, %ds\n"
    "    movw %ax, %es\n"
    "    movw %ax, %fs\n"
    "    movw %ax, %gs\n"
    "    movw %ax, %ss\n"
    "    movl $kb_x86_64_boot_stack_top, %esp\n"
    "    KB_EARLY_PUTCHAR 'K'\n"
    "    movl %cr4, %eax\n"
    "    orl $KB_CR4_PAE, %eax\n"
    "    movl %eax, %cr4\n"
    "    movl $kb_x86_64_boot_pml4, %eax\n"
    "    movl %eax, %cr3\n"
    "    movl $KB_EFER_MSR, %ecx\n"
    "    rdmsr\n"
    "    orl $KB_EFER_LME, %eax\n"
    "    wrmsr\n"
    "    movl %cr0, %eax\n"
    "    orl $(KB_CR0_PE | KB_CR0_MP | KB_CR0_NE | KB_CR0_PG), %eax\n"
    "    andl $~(KB_CR0_EM | KB_CR0_TS | KB_CR0_CD | KB_CR0_NW), %eax\n"
    "    movl %eax, %cr0\n"
    "    ljmp $0x10, $boot64_entry\n"
    ".code64\n"
    "boot64_entry:\n"
    "    movw $0x18, %ax\n"
    "    movw %ax, %ds\n"
    "    movw %ax, %es\n"
    "    movw %ax, %fs\n"
    "    movw %ax, %gs\n"
    "    movw %ax, %ss\n"
    "    lgdt kb_x86_64_boot_gdtr64(%rip)\n"
    "    lea kb_x86_64_boot_stack_top(%rip), %rsp\n"
    "    cld\n"
    "    lea __bss_start(%rip), %rdi\n"
    "    lea __bss_end(%rip), %rcx\n"
    "    subq %rdi, %rcx\n"
    "    shrq $3, %rcx\n"
    "    xorl %eax, %eax\n"
    "    rep stosq\n"
    "    lea kb_x86_64_boot_stack_top(%rip), %rsp\n"
    "    xorl %ebp, %ebp\n"
    "    KB_EARLY_PUTCHAR 'L'\n"
    "    movl kb_x86_64_saved_magic(%rip), %edi\n"
    "    movl kb_x86_64_saved_info(%rip), %esi\n"
    "    call kb_x86_64_bootstrap\n"
    ".Lhang:\n"
    "    cli\n"
    "    hlt\n"
    "    jmp .Lhang\n"
    /* 初始 GDT、页表、保存的 Multiboot 参数和引导栈数据。 */
    ".section .data.boot, \"aw\", @progbits\n"
    ".balign 4\n"
    "kb_x86_64_saved_magic:\n"
    "    .long 0\n"
    "kb_x86_64_saved_info:\n"
    "    .long 0\n"
    ".balign 16\n"
    ".globl kb_x86_64_boot_gdt\n"
    "kb_x86_64_boot_gdt:\n"
    "    .quad 0x0000000000000000\n"
    "    .quad 0x00cf9b000000ffff   \n"
    "    .quad 0x00af9b000000ffff   \n"
    "    .quad 0x00cf93000000ffff   \n"
    "    .quad 0x00affb000000ffff   \n"
    "    .quad 0x00cff3000000ffff   \n"
    "    .quad 0                    \n"
    "    .quad 0                    \n"
    "kb_x86_64_boot_gdt_end:\n"
    "kb_x86_64_boot_gdtr32:\n"
    "    .word kb_x86_64_boot_gdt_end - kb_x86_64_boot_gdt - 1\n"
    "    .long kb_x86_64_boot_gdt\n"
    ".balign 8\n"
    ".globl kb_x86_64_boot_gdtr64\n"
    "kb_x86_64_boot_gdtr64:\n"
    "    .word kb_x86_64_boot_gdt_end - kb_x86_64_boot_gdt - 1\n"
    "    .quad kb_x86_64_boot_gdt\n"
    ".balign 4096\n"
    ".globl kb_x86_64_boot_pml4\n"
    "kb_x86_64_boot_pml4:\n"
    "    .quad kb_x86_64_boot_pdpt + 0x3\n"
    "    .zero 8 * 511\n"
    ".balign 4096\n"
    "kb_x86_64_boot_pdpt:\n"
    "    .quad kb_x86_64_boot_pd0 + 0x3\n"
    "    .quad 0\n"
    "    .quad 0\n"
    "    .quad kb_x86_64_boot_pd3 + 0x3\n"
    "    .zero 8 * 508\n"
    ".balign 4096\n"
    "kb_x86_64_boot_pd0:\n"
    ".set kb_page_index, 0\n"
    ".rept 512\n"
    "    .quad (kb_page_index * 0x200000) | 0x83\n"
    "    .set kb_page_index, kb_page_index + 1\n"
    ".endr\n"
    ".balign 4096\n"
    "kb_x86_64_boot_pd3:\n"
    "    .zero 8 * 502\n"
    "    .quad 0xFEC00000 | 0x9B\n"
    "    .quad 0xFEE00000 | 0x9B\n"
    "    .zero 8 * 8\n"
    /* 16 KiB bootstrap stack；由启动代码清零后重新设置 RSP。 */
    ".section .bss, \"aw\", @nobits\n"
    ".balign 16\n"
    ".globl kb_x86_64_boot_stack_bottom\n"
    ".globl kb_x86_64_boot_stack_top\n"
    "kb_x86_64_boot_stack_bottom:\n"
    "    .space 16384\n"
    "kb_x86_64_boot_stack_top:\n"
    /* AP trampoline 的固定低地址和 mailbox 布局（与 C 端宏一致）。 */
    ".set KB_X86_64_AP_TRAMPOLINE_PHYS, 0x00007000\n"
    ".set KB_X86_64_AP_MAILBOX_PHYS, 0x00007F00\n"
    ".set KB_X86_64_AP_MAILBOX_STACK_TOP_OFF, 0\n"
    ".set KB_X86_64_AP_MAILBOX_CPU_ID_OFF, 8\n"
    ".set KB_X86_64_AP_MAILBOX_ENTRY_OFF, 16\n"
    ".set KB_X86_64_AP_MAILBOX_ARG_OFF, 24\n"
    ".extern kb_x86_64_boot_pml4\n"
    ".extern kb_x86_64_boot_gdtr64\n"
    ".extern kb_x86_64_ap_boot\n"
    /* AP 实模式入口：复制到 0x7000，由 SIPI 进入，随后切到 mailbox 栈。 */
    ".section .text.ap_tramp, \"ax\", @progbits\n"
    ".code16\n"
    ".balign 16\n"
    ".globl kb_x86_64_ap_trampoline_start\n"
    "kb_x86_64_ap_trampoline_start:\n"
    "    cli\n"
    "    cld\n"
    "    xorw %ax, %ax\n"
    "    movw %ax, %ss\n"
    "    movw $0x7F00, %sp\n"
    "    movw %cs, %ax\n"
    "    movw %ax, %ds\n"
    "    movw %ax, %es\n"
    "    lgdtl kb_ap_gdt_desc - kb_x86_64_ap_trampoline_start\n"
    "    movl %cr0, %eax\n"
    "    orl $KB_CR0_PE, %eax\n"
    "    movl %eax, %cr0\n"
    "    ljmpl $0x08, $(KB_X86_64_AP_TRAMPOLINE_PHYS + (kb_ap_pm32 - kb_x86_64_ap_trampoline_start))\n"
    ".code32\n"
    "kb_ap_pm32:\n"
    "    movw $0x18, %ax\n"
    "    movw %ax, %ds\n"
    "    movw %ax, %es\n"
    "    movw %ax, %fs\n"
    "    movw %ax, %gs\n"
    "    movw %ax, %ss\n"
    "    movl %cr0, %eax\n"
    "    andl $~(KB_CR0_EM | KB_CR0_TS | KB_CR0_CD | KB_CR0_NW), %eax\n"
    "    orl $(KB_CR0_MP | KB_CR0_NE), %eax\n"
    "    movl %eax, %cr0\n"
    "    movl %cr4, %eax\n"
    "    orl $KB_CR4_PAE, %eax\n"
    "    movl %eax, %cr4\n"
    "    movl $kb_x86_64_boot_pml4, %eax\n"
    "    movl %eax, %cr3\n"
    "    movl $KB_EFER_MSR, %ecx\n"
    "    rdmsr\n"
    "    orl $KB_EFER_LME, %eax\n"
    "    wrmsr\n"
    "    movl %cr0, %eax\n"
    "    orl $KB_CR0_PG, %eax\n"
    "    movl %eax, %cr0\n"
    "    ljmpl $0x10, $(KB_X86_64_AP_TRAMPOLINE_PHYS + (kb_ap_long64 - kb_x86_64_ap_trampoline_start))\n"
    ".code64\n"
    "kb_ap_long64:\n"
    "    movw $0x18, %ax\n"
    "    movw %ax, %ds\n"
    "    movw %ax, %es\n"
    "    movw %ax, %fs\n"
    "    movw %ax, %gs\n"
    "    movw %ax, %ss\n"
    "    movabsq $kb_x86_64_boot_gdtr64, %rax\n"
    "    lgdt (%rax)\n"
    "    movw $0x18, %ax\n"
    "    movw %ax, %ds\n"
    "    movw %ax, %es\n"
    "    movw %ax, %fs\n"
    "    movw %ax, %gs\n"
    "    movw %ax, %ss\n"
    "    movabsq $KB_X86_64_AP_MAILBOX_PHYS, %rbx\n"
    "    movq KB_X86_64_AP_MAILBOX_STACK_TOP_OFF(%rbx), %rsp\n"
    "    movl KB_X86_64_AP_MAILBOX_CPU_ID_OFF(%rbx), %edi\n"
    "    movq KB_X86_64_AP_MAILBOX_ENTRY_OFF(%rbx), %rsi\n"
    "    movq KB_X86_64_AP_MAILBOX_ARG_OFF(%rbx), %rdx\n"
    "    xorl %ebp, %ebp\n"
    "    movabsq $kb_x86_64_ap_boot, %rax\n"
    "    call *%rax\n"
    "1:\n"
    "    cli\n"
    "    hlt\n"
    "    jmp 1b\n"
    ".balign 8\n"
    "kb_ap_gdt:\n"
    "    .quad 0x0000000000000000\n"
    "    .quad 0x00cf9b000000ffff \n"
    "    .quad 0x00af9b000000ffff \n"
    "    .quad 0x00cf93000000ffff \n"
    "kb_ap_gdt_end:\n"
    "kb_ap_gdt_desc:\n"
    "    .word kb_ap_gdt_end - kb_ap_gdt - 1\n"
    "    .long KB_X86_64_AP_TRAMPOLINE_PHYS + (kb_ap_gdt - kb_x86_64_ap_trampoline_start)\n"
    ".globl kb_x86_64_ap_trampoline_end\n"
    "kb_x86_64_ap_trampoline_end:\n"
    /* 恢复 C 编译器预期的 .text 段和 64 位汇编模式。 */
    ".section .text\n"
    ".code64\n"
);

/* ------------------------------------------------------------------------- */
/* x86_64 内部常量与结构                                                     */
/* ------------------------------------------------------------------------- */

#define KB_X86_64_AP_TRAMPOLINE_PHYS      0x00007000U
#define KB_X86_64_AP_TRAMPOLINE_MAX_SIZE  0x00000F00U
#define KB_X86_64_AP_TRAMPOLINE_VECTOR    (KB_X86_64_AP_TRAMPOLINE_PHYS >> 12)
/* 4 KiB 页顶部的 mailbox；trampoline 只能使用 0x7000..0x7EFF。 */
#define KB_X86_64_AP_MAILBOX_PHYS         0x00007F00U

#define KB_X86_64_AP_MAILBOX_STACK_TOP_OFF 0U
#define KB_X86_64_AP_MAILBOX_CPU_ID_OFF    8U
#define KB_X86_64_AP_MAILBOX_ENTRY_OFF     16U
#define KB_X86_64_AP_MAILBOX_ARG_OFF       24U

#define KB_X86_64_LAPIC_BASE 0xFEE00000U
#define KB_X86_64_COM1_BASE  0x3F8U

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

struct kb_x86_64_ap_mailbox {
    uint64_t stack_top;
    uint32_t cpu_id;
    uint32_t reserved;
    uintptr_t entry;
    uintptr_t arg;
};

STATIC_ASSERT(offsetof(struct kb_x86_64_ap_mailbox, stack_top) ==
                  KB_X86_64_AP_MAILBOX_STACK_TOP_OFF,
              "AP mailbox stack_top offset");
STATIC_ASSERT(offsetof(struct kb_x86_64_ap_mailbox, cpu_id) ==
                  KB_X86_64_AP_MAILBOX_CPU_ID_OFF,
              "AP mailbox cpu_id offset");
STATIC_ASSERT(offsetof(struct kb_x86_64_ap_mailbox, entry) ==
                  KB_X86_64_AP_MAILBOX_ENTRY_OFF,
              "AP mailbox entry offset");
STATIC_ASSERT(offsetof(struct kb_x86_64_ap_mailbox, arg) ==
                  KB_X86_64_AP_MAILBOX_ARG_OFF,
              "AP mailbox arg offset");

extern uint8_t kb_x86_64_ap_trampoline_start[];
extern uint8_t kb_x86_64_ap_trampoline_end[];

/* ------------------------------------------------------------------------- */
/* 早期 I/O 辅助                                                             */
/* ------------------------------------------------------------------------- */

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

/*
 * x86_64 QEMU 早期 COM1 调试后端。
 *
 * 这个后端故意不依赖 kt-demo 的 serial/console：它在栈可用之后、正常
 * 驱动初始化之前就可以输出，便于定位最早的启动问题。
 */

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

/*
 * kb x86_64 boot info 构造与最终 handoff。
 *
 * 这里只处理启动所需的最小 Multiboot1 子集：memory map、cmdline 和
 * bootloader name。平台描述目前来自编译期 profile（QEMU q35 + CPU 数量）。
 */

static struct kb_boot_info g_boot_info;
static struct kb_memory_region g_memory_regions[KB_CONFIG_MAX_MEMORY_REGIONS];
static struct kb_cpu_info g_cpus[KB_CONFIG_CPU_COUNT];
static struct kb_x86_64_boot_state g_x86_64_boot_state;

static NORETURN void boot_fail(const char *message)
{
#if KB_CONFIG_DEBUG
    kb_debug_puts(message);
    kb_debug_puts("\n");
#else
    (void)message;
#endif
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

static uint32_t map_memory_type(uint32_t multiboot_type)
{
    switch (multiboot_type) {
    case 1U:
        return KB_MEMORY_USABLE;
    case 2U:
        return KB_MEMORY_RESERVED;
    case 3U:
        return KB_MEMORY_ACPI_RECLAIM;
    case 4U:
        return KB_MEMORY_ACPI_NVS;
    case 5U:
        return KB_MEMORY_BAD;
    default:
        return KB_MEMORY_RESERVED;
    }
}

static void add_memory_region(uint64_t base, uint64_t size, uint32_t type,
                              uint32_t *count)
{
    if (size == 0U)
        return;
    if (*count >= KB_CONFIG_MAX_MEMORY_REGIONS)
        boot_fail("kb: too many memory regions");
    g_memory_regions[*count].base = base;
    g_memory_regions[*count].size = size;
    g_memory_regions[*count].type = type;
    g_memory_regions[*count].flags = KB_MEMORY_FLAG_NONE;
    (*count)++;
}

static uint32_t copy_memory_map(const struct kb_multiboot_info *mb)
{
    uint32_t count = 0U;
    uintptr_t cursor;
    uintptr_t end;

    if ((mb->flags & KB_MULTIBOOT_INFO_MEM_MAP) != 0U &&
        mb->mmap_addr != 0U && mb->mmap_length != 0U) {
        cursor = (uintptr_t)mb->mmap_addr;
        end = cursor + (uintptr_t)mb->mmap_length;

        while (cursor + sizeof(uint32_t) <= end) {
            const struct kb_multiboot_mmap_entry *entry =
                (const struct kb_multiboot_mmap_entry *)cursor;
            uintptr_t next;

            if (entry->size < 20U)
                boot_fail("kb: invalid multiboot mmap entry");
            next = cursor + (uintptr_t)entry->size + sizeof(uint32_t);
            if (next > end || next <= cursor)
                boot_fail("kb: corrupt multiboot mmap length");

            add_memory_region(entry->base_addr, entry->length,
                              map_memory_type(entry->type), &count);
            cursor = next;
        }
        if (cursor != end)
            boot_fail("kb: truncated multiboot mmap");
        return count;
    }

    if ((mb->flags & KB_MULTIBOOT_INFO_MEMORY) != 0U) {
        uint64_t lower = (uint64_t)mb->mem_lower * 1024ULL;
        uint64_t upper = (uint64_t)mb->mem_upper * 1024ULL;

        if (lower > 0U)
            add_memory_region(0U, lower, KB_MEMORY_USABLE, &count);
        if (lower < 0x100000ULL)
            add_memory_region(lower, 0x100000ULL - lower,
                              KB_MEMORY_RESERVED, &count);
        if (upper > 0U)
            add_memory_region(0x100000ULL, upper, KB_MEMORY_USABLE,
                              &count);
        return count;
    }

    boot_fail("kb: bootloader supplied no memory information");
}

static void init_boot_info(const struct kb_multiboot_info *mb)
{
    const char *loader = NULL;
    const char *cmdline = NULL;

    g_x86_64_boot_state.gdt = kb_x86_64_boot_gdt;
    g_x86_64_boot_state.pml4 = kb_x86_64_boot_pml4;
    g_x86_64_boot_state.stack_top =
        (uintptr_t)kb_x86_64_boot_stack_top;

    g_boot_info.magic = KB_BOOT_INFO_MAGIC;
    g_boot_info.version = KB_BOOT_INFO_VERSION;
    g_boot_info.size = (uint16_t)sizeof(g_boot_info);
    g_boot_info.features = KB_FEATURE_MMU;
    g_boot_info.arch = KB_ARCH_X86_64;
    g_boot_info.boot_protocol = KB_BOOT_PROTOCOL_MULTIBOOT1;
    g_boot_info.virt_mode = KB_VIRT_NONE;
    g_boot_info.boot_cpu_id = 0U;
    g_boot_info.cpu_count = (uint32_t)KB_CONFIG_CPU_COUNT;
    if (g_boot_info.cpu_count > 1U)
        g_boot_info.features |= KB_FEATURE_SMP;

    if ((mb->flags & KB_MULTIBOOT_INFO_BOOT_LOADER_NAME) != 0U &&
        mb->boot_loader_name != 0U)
        loader = (const char *)(uintptr_t)mb->boot_loader_name;
    if ((mb->flags & KB_MULTIBOOT_INFO_CMDLINE) != 0U &&
        mb->cmdline != 0U)
        cmdline = (const char *)(uintptr_t)mb->cmdline;

    g_boot_info.platform_name = "qemu-q35";
    g_boot_info.bootloader_name = loader;
    g_boot_info.cmdline = cmdline;
    g_boot_info.memory_region_count = copy_memory_map(mb);
    g_boot_info.memory_regions = g_memory_regions;

    for (uint32_t cpu = 0U; cpu < (uint32_t)KB_CONFIG_CPU_COUNT; cpu++) {
        g_cpus[cpu].id = cpu;
        g_cpus[cpu].flags = (cpu == 0U) ? KB_CPU_FLAG_BOOT : 0U;
        g_cpus[cpu].hardware_id = (uint64_t)cpu;
    }
    g_boot_info.cpus = g_cpus;

    g_boot_info.fdt = NULL;
    g_boot_info.fdt_size = 0U;
    g_boot_info.acpi_rsdp = NULL;
    g_boot_info.firmware_data = mb;
    g_boot_info.firmware_data_size = sizeof(*mb);
    g_boot_info.arch_state = &g_x86_64_boot_state;
}

NORETURN void kb_x86_64_bootstrap(uint32_t magic, uint32_t info_phys)
{
    const struct kb_multiboot_info *mb;
    const struct kb_boot_info *info = &g_boot_info;

#if KB_CONFIG_DEBUG
    kb_x86_64_debug_init();
    /* 32 位入口和 64 位阶段已分别发出 K/L 心跳；这里另起一行。 */
    kb_debug_puts("\n");
    kb_debug_puts("kb: x86_64 multiboot1 entry\n");
#endif

    if (magic != KB_MULTIBOOT_BOOTLOADER_MAGIC)
        boot_fail("kb: bad multiboot magic");
    if (info_phys == 0U)
        boot_fail("kb: null multiboot info");

    mb = (const struct kb_multiboot_info *)(uintptr_t)info_phys;
    init_boot_info(mb);

#if KB_CONFIG_DEBUG
    kb_debug_puts("kb: platform=");
    kb_debug_puts(info->platform_name);
    kb_debug_puts(" cpu_count=");
    kb_debug_hex64(info->cpu_count);
    kb_debug_puts(" memory_regions=");
    kb_debug_hex64(info->memory_region_count);
    kb_debug_puts("\n");
    if (info->bootloader_name != NULL) {
        kb_debug_puts("kb: bootloader=");
        kb_debug_puts(info->bootloader_name);
        kb_debug_puts("\n");
    }
    kb_debug_puts("kb: handoff -> kb_payload_entry\n");
#endif

    kb_payload_entry(info);

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

const struct kb_boot_info *kb_x86_64_boot_info(void)
{
    return &g_boot_info;
}

/*
 * kb x86_64 AP 启动后端。
 *
 * v0 使用 xAPIC INIT-SIPI 和低地址 trampoline，只支持顺序启动 AP：
 * 前一个 AP 报到以后再启动下一个。BSP 必须先建立本地 APIC（包括
 * APIC enable 和 SVR 使能），这里只负责投递 INIT/SIPI，不接管内核
 * 的 LAPIC 定时器、中断路由或 IRQ 初始化。
 */

extern uint8_t kb_x86_64_ap_trampoline_start[];
extern uint8_t kb_x86_64_ap_trampoline_end[];

#define KB_X86_64_ICR_BUSY   (1U << 12)
#define KB_X86_64_ICR_LEVEL  (1U << 14)
#define KB_X86_64_ICR_LOW_OFF  0x300U
#define KB_X86_64_ICR_HIGH_OFF 0x310U
#define KB_X86_64_SVR_OFF      0x0F0U

#define KB_X86_64_PIT_CMD_PORT 0x43U
#define KB_X86_64_PIT_CH2_PORT 0x42U
#define KB_X86_64_PIT_PORT61   0x61U
#define KB_X86_64_PIT_INPUT_HZ 1193182ULL
#define KB_X86_64_PIT_CMD_CH2  0xB0U
#define KB_X86_64_PIT_OUT_BIT  0x20U
#define KB_X86_64_PIT_CHUNK_US 50000U
#define KB_X86_64_PIT_MAX_COUNT 0xFFFFU

static bool g_ap_prepared;



static inline uint32_t kb_lapic_read(uint32_t offset)
{
    return *(volatile uint32_t *)(uintptr_t)(KB_X86_64_LAPIC_BASE + offset);
}

static inline void kb_lapic_write(uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)(KB_X86_64_LAPIC_BASE + offset) = value;
}

static void kb_pit_wait(uint32_t count)
{
    uint8_t port61 = kb_inb(KB_X86_64_PIT_PORT61);

    kb_outb(KB_X86_64_PIT_PORT61, (uint8_t)(port61 & ~0x03U));
    kb_outb(KB_X86_64_PIT_CMD_PORT, KB_X86_64_PIT_CMD_CH2);
    kb_outb(KB_X86_64_PIT_CH2_PORT, (uint8_t)count);
    kb_outb(KB_X86_64_PIT_CH2_PORT, (uint8_t)(count >> 8));
    kb_outb(KB_X86_64_PIT_PORT61,
            (uint8_t)((port61 & ~0x02U) | 0x01U));

    while ((kb_inb(KB_X86_64_PIT_PORT61) & KB_X86_64_PIT_OUT_BIT) == 0U)
        __asm__ volatile("pause");

    kb_outb(KB_X86_64_PIT_PORT61, (uint8_t)(port61 & ~0x03U));
}

static void kb_delay_us(uint32_t us)
{
    while (us != 0U) {
        uint32_t chunk = us > KB_X86_64_PIT_CHUNK_US
                             ? KB_X86_64_PIT_CHUNK_US
                             : us;
        uint64_t ticks = ((uint64_t)chunk * KB_X86_64_PIT_INPUT_HZ + 999999ULL) /
                         1000000ULL;
        uint32_t count = (uint32_t)ticks;

        if (count == 0U)
            count = 1U;
        if (count > KB_X86_64_PIT_MAX_COUNT)
            count = KB_X86_64_PIT_MAX_COUNT;
        kb_pit_wait(count);
        us -= chunk;
    }
}

static enum kb_status kb_ap_prepare(void)
{
    uintptr_t size;
    uintptr_t i;

    if (g_ap_prepared)
        return KB_OK;

    size = (uintptr_t)kb_x86_64_ap_trampoline_end -
           (uintptr_t)kb_x86_64_ap_trampoline_start;
    if (size == 0U || size > KB_X86_64_AP_TRAMPOLINE_MAX_SIZE)
        return KB_ERR_RESOURCE;

    for (i = 0U; i < KB_X86_64_AP_TRAMPOLINE_MAX_SIZE; i += 8U)
        *(volatile uint64_t *)(uintptr_t)(KB_X86_64_AP_TRAMPOLINE_PHYS + i) = 0U;
    for (i = 0U; i < size; i++)
        *(volatile uint8_t *)(uintptr_t)(KB_X86_64_AP_TRAMPOLINE_PHYS + i) =
            kb_x86_64_ap_trampoline_start[i];

    __asm__ volatile("mfence" : : : "memory");
    g_ap_prepared = true;
    return KB_OK;
}

static void kb_wait_icr_idle(void)
{
    while ((kb_lapic_read(KB_X86_64_ICR_LOW_OFF) & KB_X86_64_ICR_BUSY) != 0U)
        __asm__ volatile("pause");
}

static void kb_send_icr(uint32_t apic_id, uint32_t low)
{
    kb_wait_icr_idle();
    __asm__ volatile("mfence" : : : "memory");
    kb_lapic_write(KB_X86_64_ICR_HIGH_OFF, (apic_id & 0xFFU) << 24);
    kb_lapic_write(KB_X86_64_ICR_LOW_OFF, low);
    kb_wait_icr_idle();
}

enum kb_status kb_cpu_start(uint32_t cpu_id, uintptr_t stack_top,
                            kb_cpu_entry_fn entry, void *arg)
{
    const struct kb_boot_info *boot = kb_x86_64_boot_info();
    volatile struct kb_x86_64_ap_mailbox *mailbox;
    uint32_t apic_id;
    enum kb_status status;

    if (boot->magic != KB_BOOT_INFO_MAGIC || boot->cpus == NULL ||
        cpu_id == 0U || cpu_id >= boot->cpu_count ||
        stack_top == 0U || entry == NULL)
        return KB_ERR_ARGUMENT;

    if ((kb_lapic_read(KB_X86_64_SVR_OFF) & 0x100U) == 0U)
        return KB_ERR_UNSUPPORTED;

    status = kb_ap_prepare();
    if (status != KB_OK)
        return status;

    apic_id = (uint32_t)boot->cpus[cpu_id].hardware_id;
    if (apic_id > 0xFFU)
        return KB_ERR_UNSUPPORTED;

    mailbox = (volatile struct kb_x86_64_ap_mailbox *)(uintptr_t)
        KB_X86_64_AP_MAILBOX_PHYS;
    mailbox->stack_top = (uint64_t)stack_top;
    mailbox->cpu_id = cpu_id;
    mailbox->reserved = 0U;
    mailbox->entry = (uintptr_t)entry;
    mailbox->arg = (uintptr_t)arg;
    __asm__ volatile("mfence" : : : "memory");

    kb_send_icr(apic_id, 0x00004500U); /* INIT assert */
    kb_delay_us(10000U);
    kb_send_icr(apic_id, 0x00004600U | KB_X86_64_AP_TRAMPOLINE_VECTOR);
    kb_delay_us(200U);
    kb_send_icr(apic_id, 0x00004600U | KB_X86_64_AP_TRAMPOLINE_VECTOR);

    return KB_OK;
}

NORETURN void kb_x86_64_ap_boot(uint32_t cpu_id, kb_cpu_entry_fn entry,
                                void *arg)
{
    if (entry != NULL)
        entry(cpu_id, arg);

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

/*
 * kb x86_64 QEMU 系统复位/关机后端。
 *
 * 当前 x86_64 目标是 QEMU q35，因此使用 QEMU 暴露的 ACPI/传统端口；
 * 不解析 ACPI DSDT，也不实现真实板卡的 PMIC/EC 电源管理。
 */




static NORETURN void kb_halt_forever(void)
{
    for (;;)
        __asm__ volatile("cli; hlt");
}

NORETURN void kb_system_reset(void)
{
    __asm__ volatile("cli");

    /* 请先清空 8042 输入缓冲区，再通过键盘控制器触发 pulse reset。 */
    for (uint32_t i = 0U; i < 100000U; i++) {
        if ((kb_inb(0x64U) & 0x02U) == 0U)
            break;
    }
    kb_outb(0x64U, 0xFEU);
    kb_halt_forever();
}

NORETURN void kb_system_poweroff(void)
{
    __asm__ volatile("cli");

    /* QEMU q35 常用 ACPI S5 入口；保留更老的 QEMU 兼容写入顺序。 */
    kb_outw(0x604U, 0x2000U);
    kb_outw(0xB004U, 0x2000U);
    kb_outw(0x4004U, 0x3400U);
    kb_halt_forever();
}

#endif /* KB_IMPLEMENTATION */

#endif /* KB_H */
