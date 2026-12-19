/*
 * kb RISC-V 64 SBI client。
 *
 * 调用约定：a7=EID，a6=FID，a0..a5 参数；返回 a0=error，a1=value。
 * 这里只实现 kb 需要的 BASE/HSM/SRST 子集，不实现 SBI 服务端。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "internal.h"

struct kb_sbi_ret {
    int64_t error;
    uint64_t value;
};

static struct kb_sbi_ret kb_sbi_ecall(uint64_t eid, uint64_t fid,
                                      uint64_t arg0, uint64_t arg1,
                                      uint64_t arg2)
{
    register uint64_t a0 __asm__("a0") = arg0;
    register uint64_t a1 __asm__("a1") = arg1;
    register uint64_t a2 __asm__("a2") = arg2;
    register uint64_t a6 __asm__("a6") = fid;
    register uint64_t a7 __asm__("a7") = eid;
    struct kb_sbi_ret result;

    __asm__ volatile("ecall"
                     : "+r"(a0), "+r"(a1)
                     : "r"(a2), "r"(a6), "r"(a7)
                     : "memory");
    result.error = (int64_t)a0;
    result.value = a1;
    return result;
}

static uint32_t g_spec_version;
static uint32_t g_hsm_available;
static uint32_t g_srst_available;

void kb_riscv64_sbi_init(void)
{
    struct kb_sbi_ret version;
    struct kb_sbi_ret hsm;
    struct kb_sbi_ret srst;

    version = kb_sbi_ecall(KB_SBI_EXT_BASE, KB_SBI_BASE_GET_SPEC_VERSION,
                           0U, 0U, 0U);
    g_spec_version = (version.error == KB_SBI_SUCCESS)
                         ? (uint32_t)version.value
                         : 0U;

    hsm = kb_sbi_ecall(KB_SBI_EXT_BASE, KB_SBI_BASE_PROBE_EXTENSION,
                       KB_SBI_EXT_HSM, 0U, 0U);
    g_hsm_available = (hsm.error == KB_SBI_SUCCESS && hsm.value != 0U) ? 1U
                                                                      : 0U;

    srst = kb_sbi_ecall(KB_SBI_EXT_BASE, KB_SBI_BASE_PROBE_EXTENSION,
                        KB_SBI_EXT_SRST, 0U, 0U);
    g_srst_available = (srst.error == KB_SBI_SUCCESS && srst.value != 0U)
                           ? 1U
                           : 0U;
}

uint32_t kb_riscv64_sbi_spec_version(void)
{
    return g_spec_version;
}

uint32_t kb_riscv64_sbi_hsm_available(void)
{
    return g_hsm_available;
}

uint32_t kb_riscv64_sbi_srst_available(void)
{
    return g_srst_available;
}

int64_t kb_riscv64_sbi_hart_start(uint64_t hartid, uint64_t start_addr,
                                  uint64_t opaque)
{
    struct kb_sbi_ret result = kb_sbi_ecall(
        KB_SBI_EXT_HSM, KB_SBI_HSM_HART_START, hartid, start_addr, opaque);

    return result.error;
}

int64_t kb_riscv64_sbi_hart_get_status(uint64_t hartid, uint64_t *state)
{
    struct kb_sbi_ret result =
        kb_sbi_ecall(KB_SBI_EXT_HSM, KB_SBI_HSM_HART_GET_STATUS, hartid, 0U,
                     0U);

    if (result.error == KB_SBI_SUCCESS && state != NULL)
        *state = result.value;
    return result.error;
}

int64_t kb_riscv64_sbi_system_reset(uint64_t type, uint64_t reason)
{
    struct kb_sbi_ret result = kb_sbi_ecall(
        KB_SBI_EXT_SRST, KB_SBI_SRST_RESET, type, reason, 0U);

    return result.error;
}
