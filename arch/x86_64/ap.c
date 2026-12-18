/*
 * kb x86_64 AP 启动后端。
 *
 * v0 使用 xAPIC INIT-SIPI 和低地址 trampoline，只支持顺序启动 AP：
 * 前一个 AP 报到以后再启动下一个。BSP 必须先建立本地 APIC（包括
 * APIC enable 和 SVR 使能），这里只负责投递 INIT/SIPI，不接管内核
 * 的 LAPIC 定时器、中断路由或 IRQ 初始化。
 */

#include "kb/kb.h"
#include "kb/config.h"
#include "kb/debug.h"
#include "kb/x86_64.h"
#include "internal.h"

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
