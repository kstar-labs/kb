/*
 * kb AArch64 PSCI 调用后端。
 *
 * PSCI conduit 由 DTB /psci/method 或 EL fallback 选择；EL2->EL1 模式下
 * EL1 发出的 SMC 由 vectors.S 的 EL2 proxy 转发。这里只实现 kb 需要的
 * VERSION/CPU_ON/SYSTEM_OFF/SYSTEM_RESET 几个调用。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "internal.h"

static uint32_t g_psci_method;
static uint64_t g_psci_cpu_on;
static uint64_t g_psci_system_off;
static uint64_t g_psci_system_reset;

void kb_aarch64_psci_setup(uint32_t method, uint64_t cpu_on,
                           uint64_t system_off, uint64_t system_reset)
{
    g_psci_method = method;
    g_psci_cpu_on = (cpu_on != 0U) ? cpu_on : KB_AARCH64_PSCI_CPU_ON_FN;
    g_psci_system_off = (system_off != 0U) ? system_off
                                           : KB_AARCH64_PSCI_SYSTEM_OFF_FN;
    g_psci_system_reset = (system_reset != 0U)
                              ? system_reset
                              : KB_AARCH64_PSCI_SYSTEM_RESET_FN;
}

uint32_t kb_aarch64_psci_method(void)
{
    return g_psci_method;
}

int64_t kb_aarch64_psci_call(uint64_t function, uint64_t a1, uint64_t a2,
                             uint64_t a3)
{
    register uint64_t x0 __asm__("x0") = function;
    register uint64_t x1 __asm__("x1") = a1;
    register uint64_t x2 __asm__("x2") = a2;
    register uint64_t x3 __asm__("x3") = a3;

    if (g_psci_method == KB_AARCH64_PSCI_HVC) {
        __asm__ volatile("hvc #0"
                         : "+r"(x0)
                         : "r"(x1), "r"(x2), "r"(x3)
                         : "x16", "x17", "memory");
    } else if (g_psci_method == KB_AARCH64_PSCI_SMC) {
        __asm__ volatile("smc #0"
                         : "+r"(x0)
                         : "r"(x1), "r"(x2), "r"(x3)
                         : "x16", "x17", "memory");
    } else {
        return -1;
    }

    return (int64_t)x0;
}

uint32_t kb_aarch64_psci_version(void)
{
    int64_t result;

    if (g_psci_method == KB_AARCH64_PSCI_NONE)
        return 0U;
    result = kb_aarch64_psci_call(KB_AARCH64_PSCI_VERSION_FN, 0U, 0U, 0U);
    return (result < 0) ? 0U : (uint32_t)result;
}

int64_t kb_aarch64_psci_cpu_on(uint64_t target_cpu, uint64_t entry_point,
                               uint64_t context_id)
{
    return kb_aarch64_psci_call(g_psci_cpu_on, target_cpu, entry_point,
                                context_id);
}

int64_t kb_aarch64_psci_system_off(void)
{
    return kb_aarch64_psci_call(g_psci_system_off, 0U, 0U, 0U);
}

int64_t kb_aarch64_psci_system_reset(void)
{
    return kb_aarch64_psci_call(g_psci_system_reset, 0U, 0U, 0U);
}
