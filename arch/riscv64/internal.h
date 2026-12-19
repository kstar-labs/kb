#ifndef KB_RISCV64_INTERNAL_H
#define KB_RISCV64_INTERNAL_H

/*
 * RISC-V 64 架构内部常量与私有接口。
 * 汇编源中的栈大小、mailbox 偏移与这里保持一致。
 */

#define KB_RISCV64_STACK_SIZE 16384U
#define KB_RISCV64_AP_MAILBOX_STACK_TOP_OFF 0U
#define KB_RISCV64_AP_MAILBOX_CPU_ID_OFF    8U
#define KB_RISCV64_AP_MAILBOX_ENTRY_OFF     16U
#define KB_RISCV64_AP_MAILBOX_ARG_OFF       24U
#define KB_RISCV64_MMU_MAX_L1_TABLES        16U

/* SBI 扩展 EID / FID 与返回码。 */
#define KB_SBI_EXT_BASE 0x10ULL
#define KB_SBI_EXT_HSM  0x48534DULL
#define KB_SBI_EXT_SRST 0x53525354ULL

#define KB_SBI_BASE_GET_SPEC_VERSION 0U
#define KB_SBI_BASE_PROBE_EXTENSION  3U
#define KB_SBI_HSM_HART_START        0U
#define KB_SBI_HSM_HART_GET_STATUS   2U
#define KB_SBI_SRST_RESET            0U
#define KB_SBI_SRST_TYPE_SHUTDOWN    0U
#define KB_SBI_SRST_TYPE_COLD_REBOOT 1U

#define KB_SBI_SUCCESS               0
#define KB_SBI_ERR_FAILED            (-1)
#define KB_SBI_ERR_NOT_SUPPORTED     (-2)
#define KB_SBI_ERR_INVALID_PARAM     (-3)
#define KB_SBI_ERR_DENIED            (-4)
#define KB_SBI_ERR_INVALID_ADDRESS   (-5)
#define KB_SBI_ERR_ALREADY_AVAILABLE (-6)

#ifndef __ASSEMBLER__

#include "ktypes.h"
#include "kb/kb.h"
#include "kb/config.h"
#include "kb/riscv64.h"

struct kb_riscv64_ap_mailbox {
    uint64_t stack_top;
    uint32_t cpu_id;
    uint32_t reserved;
    uintptr_t entry;
    uintptr_t arg;
};

STATIC_ASSERT(offsetof(struct kb_riscv64_ap_mailbox, stack_top) ==
                  KB_RISCV64_AP_MAILBOX_STACK_TOP_OFF,
              "RV64 AP mailbox stack_top offset");
STATIC_ASSERT(offsetof(struct kb_riscv64_ap_mailbox, cpu_id) ==
                  KB_RISCV64_AP_MAILBOX_CPU_ID_OFF,
              "RV64 AP mailbox cpu_id offset");
STATIC_ASSERT(offsetof(struct kb_riscv64_ap_mailbox, entry) ==
                  KB_RISCV64_AP_MAILBOX_ENTRY_OFF,
              "RV64 AP mailbox entry offset");
STATIC_ASSERT(offsetof(struct kb_riscv64_ap_mailbox, arg) ==
                  KB_RISCV64_AP_MAILBOX_ARG_OFF,
              "RV64 AP mailbox arg offset");

/* 汇编写入的启动状态/栈/入口/页表符号。 */
extern uint64_t kb_riscv64_saved_hartid;
extern uint64_t kb_riscv64_saved_dtb;
extern uint64_t kb_riscv64_vma_offset_value;
extern char kb_riscv64_entry[];
extern char kb_riscv64_ap_entry[];
extern char kb_riscv64_trap_entry[];
extern uint8_t kb_riscv64_boot_stacks[];
extern uint64_t kb_riscv64_page_table_root[];

/* 早期 MMU 初始化；在分页前以物理地址执行。 */
void kb_riscv64_mmu_init_primary(uint64_t vma_offset);
void kb_riscv64_mmu_enable_existing(uint64_t vma_offset);
uintptr_t kb_riscv64_ap_entry_pa(void);

/* BSP/AP 的 C 侧入口。 */
NORETURN void kb_riscv64_bootstrap(void);
NORETURN void kb_riscv64_ap_main(uint32_t cpu_id, kb_cpu_entry_fn entry,
                                 void *arg);
NORETURN void kb_riscv64_fatal_exception(uint64_t cause, uint64_t epc,
                                         uint64_t tval);

const struct kb_boot_info *kb_riscv64_boot_info(void);
uint64_t kb_riscv64_vma_offset(void);
void kb_riscv64_debug_init(void);

/* SBI 后端。 */
void kb_riscv64_sbi_init(void);
uint32_t kb_riscv64_sbi_spec_version(void);
uint32_t kb_riscv64_sbi_hsm_available(void);
uint32_t kb_riscv64_sbi_srst_available(void);
int64_t kb_riscv64_sbi_hart_start(uint64_t hartid, uint64_t start_addr,
                                  uint64_t opaque);
int64_t kb_riscv64_sbi_hart_get_status(uint64_t hartid, uint64_t *state);
int64_t kb_riscv64_sbi_system_reset(uint64_t type, uint64_t reason);

static inline uint64_t kb_riscv64_read_satp(void)
{
    uint64_t value;

    __asm__ volatile("csrr %0, satp" : "=r"(value));
    return value;
}

static inline uint64_t kb_riscv64_read_stvec(void)
{
    uint64_t value;

    __asm__ volatile("csrr %0, stvec" : "=r"(value));
    return value;
}

#endif /* !__ASSEMBLER__ */

#endif /* KB_RISCV64_INTERNAL_H */
