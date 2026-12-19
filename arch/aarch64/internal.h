#ifndef KB_AARCH64_INTERNAL_H
#define KB_AARCH64_INTERNAL_H

/*
 * AArch64 架构内部常量与私有接口。
 * 这个头文件只被 C 源包含；汇编源中的栈大小和 mailbox 偏移与这里保持
 * 同步（见 entry.S / mmu.c / ap.c 的 STATIC_ASSERT）。
 */

/* 每个 CPU 的早期启动栈和 EL2 proxy 栈大小；entry.S 中硬编码同名常量。 */
#define KB_AARCH64_STACK_SIZE       16384U
#define KB_AARCH64_EL2_STACK_SIZE   16384U

#define KB_AARCH64_AP_MAILBOX_STACK_TOP_OFF 0U
#define KB_AARCH64_AP_MAILBOX_CPU_ID_OFF    8U
#define KB_AARCH64_AP_MAILBOX_ENTRY_OFF     16U
#define KB_AARCH64_AP_MAILBOX_ARG_OFF       24U

/* PSCI 0.2+ 标准 function IDs；FDT /psci 属性可覆盖部分条目。 */
#define KB_AARCH64_PSCI_VERSION_FN      0x84000000ULL
#define KB_AARCH64_PSCI_CPU_ON_FN       0xC4000003ULL
#define KB_AARCH64_PSCI_SYSTEM_OFF_FN   0x84000008ULL
#define KB_AARCH64_PSCI_SYSTEM_RESET_FN 0x84000009ULL

/* CPU setup 的返回值。 */
#define KB_AARCH64_SETUP_STAY    0U
#define KB_AARCH64_SETUP_DESCEND 1U
#define KB_AARCH64_SETUP_FAIL    2U

#ifndef __ASSEMBLER__

#include "ktypes.h"
#include "kb/kb.h"
#include "kb/config.h"
#include "kb/aarch64.h"

struct kb_aarch64_ap_mailbox {
    uint64_t stack_top;
    uint32_t cpu_id;
    uint32_t reserved;
    uintptr_t entry;
    uintptr_t arg;
};

STATIC_ASSERT(offsetof(struct kb_aarch64_ap_mailbox, stack_top) ==
                  KB_AARCH64_AP_MAILBOX_STACK_TOP_OFF,
              "AArch64 AP mailbox stack_top offset");
STATIC_ASSERT(offsetof(struct kb_aarch64_ap_mailbox, cpu_id) ==
                  KB_AARCH64_AP_MAILBOX_CPU_ID_OFF,
              "AArch64 AP mailbox cpu_id offset");
STATIC_ASSERT(offsetof(struct kb_aarch64_ap_mailbox, entry) ==
                  KB_AARCH64_AP_MAILBOX_ENTRY_OFF,
              "AArch64 AP mailbox entry offset");
STATIC_ASSERT(offsetof(struct kb_aarch64_ap_mailbox, arg) ==
                  KB_AARCH64_AP_MAILBOX_ARG_OFF,
              "AArch64 AP mailbox arg offset");

/* 最小 FDT 解析结果。memory_regions/cpus 由调用方提供存储。 */
struct kb_aarch64_fdt_info {
    uint64_t total_size;
    const char *cmdline;
    const char *model;
    const char *compatible;
    uint32_t psci_method; /* enum kb_aarch64_psci_method */
    uint32_t psci_present;
    uint64_t psci_cpu_on;
    uint64_t psci_system_off;
    uint64_t psci_system_reset;
    uint32_t cpu_count;
    uint32_t memory_count;
};

enum kb_aarch64_fdt_status {
    KB_AARCH64_FDT_OK = 0,
    KB_AARCH64_FDT_BAD_MAGIC,
    KB_AARCH64_FDT_TRUNCATED,
    KB_AARCH64_FDT_TOO_MANY_REGIONS,
    KB_AARCH64_FDT_MALFORMED
};

enum kb_aarch64_fdt_status kb_aarch64_fdt_parse(
    const void *fdt, struct kb_memory_region *regions, uint32_t region_cap,
    struct kb_cpu_info *cpus, uint32_t cpu_cap,
    struct kb_aarch64_fdt_info *info);

/* 汇编写入的启动状态/栈/向量符号。 */
extern uint64_t kb_aarch64_saved_dtb;
extern char kb_aarch64_image_header[];
extern uint8_t kb_aarch64_boot_stacks[];
extern uint8_t kb_aarch64_el2_stacks[];
extern char kb_aarch64_el1_entry[];
extern char kb_aarch64_ap_el1_entry[];
extern char kb_aarch64_el1_vectors[];
extern char kb_aarch64_el2_vectors[];

/* 由与 payload 一起链接的 kb_boot_aarch64.ld 提供。 */
extern char __kb_vma_offset[];

/* 早期初始化和 MMU handoff；在 MMU 打开之前以物理地址执行。 */
uint32_t kb_aarch64_cpu_setup(uint32_t is_ap, uint32_t cpu_id);
void kb_aarch64_mmu_init_primary(uint64_t vma_offset);
void kb_aarch64_mmu_enable_existing(uint64_t vma_offset);

/* BSP/AP 的 C 侧入口。 */
NORETURN void kb_aarch64_bootstrap(void);
NORETURN void kb_aarch64_ap_main(uint32_t cpu_id, kb_cpu_entry_fn entry,
                                 void *arg);
NORETURN void kb_aarch64_fatal_exception(void);

const struct kb_boot_info *kb_aarch64_boot_info(void);
void kb_aarch64_debug_init(void);

/* PSCI 后端配置与调用。 */
void kb_aarch64_psci_setup(uint32_t method, uint64_t cpu_on,
                           uint64_t system_off, uint64_t system_reset);
uint32_t kb_aarch64_psci_method(void);
int64_t kb_aarch64_psci_call(uint64_t function, uint64_t a1, uint64_t a2,
                             uint64_t a3);
uint32_t kb_aarch64_psci_version(void);
int64_t kb_aarch64_psci_cpu_on(uint64_t target_cpu, uint64_t entry_point,
                               uint64_t context_id);
int64_t kb_aarch64_psci_system_off(void);
int64_t kb_aarch64_psci_system_reset(void);

static inline uint64_t kb_aarch64_read_current_el(void)
{
    uint64_t value;

    __asm__ volatile("mrs %0, CurrentEL" : "=r"(value));
    return (value >> 2) & 0x3ULL;
}

static inline uint64_t kb_aarch64_read_mpidr(void)
{
    uint64_t value;

    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(value));
    return value;
}

static inline uint64_t kb_aarch64_read_id_aa64mmfr1(void)
{
    uint64_t value;

    __asm__ volatile("mrs %0, id_aa64mmfr1_el1" : "=r"(value));
    return value;
}

static inline uint64_t kb_aarch64_read_hcr_el2(void)
{
    uint64_t value;

    __asm__ volatile("mrs %0, hcr_el2" : "=r"(value));
    return value;
}

static inline void kb_aarch64_write_hcr_el2(uint64_t value)
{
    __asm__ volatile("msr hcr_el2, %0" : : "r"(value) : "memory");
}

static inline uint64_t kb_aarch64_read_cptr_el2(void)
{
    uint64_t value;

    __asm__ volatile("mrs %0, cptr_el2" : "=r"(value));
    return value;
}

static inline void kb_aarch64_write_cptr_el2(uint64_t value)
{
    __asm__ volatile("msr cptr_el2, %0" : : "r"(value) : "memory");
}

static inline void kb_aarch64_write_cnthctl_el2(uint64_t value)
{
    __asm__ volatile("msr cnthctl_el2, %0" : : "r"(value) : "memory");
}

static inline void kb_aarch64_write_cntvoff_el2(uint64_t value)
{
    __asm__ volatile("msr cntvoff_el2, %0" : : "r"(value) : "memory");
}

static inline void kb_aarch64_write_vbar_el2(uint64_t value)
{
    __asm__ volatile("msr vbar_el2, %0" : : "r"(value) : "memory");
}

static inline void kb_aarch64_write_spsr_el2(uint64_t value)
{
    __asm__ volatile("msr spsr_el2, %0" : : "r"(value) : "memory");
}

static inline void kb_aarch64_write_elr_el2(uint64_t value)
{
    __asm__ volatile("msr elr_el2, %0" : : "r"(value) : "memory");
}

static inline void kb_aarch64_write_sp_el1(uint64_t value)
{
    __asm__ volatile("msr sp_el1, %0" : : "r"(value) : "memory");
}

static inline uint64_t kb_aarch64_read_ttbr0_el1(void)
{
    uint64_t value;

    __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(value));
    return value;
}

static inline uint64_t kb_aarch64_read_ttbr1_el1(void)
{
    uint64_t value;

    __asm__ volatile("mrs %0, ttbr1_el1" : "=r"(value));
    return value;
}

#endif /* !__ASSEMBLER__ */

#endif /* KB_AARCH64_INTERNAL_H */
