/*
 * kb AArch64 初始页表与 MMU 切换。
 *
 * 页表内容由 platform profile 提供：normal_regions / device_regions 给出
 * 早期必须映射的物理窗口。第一版使用 4 KiB granule / 48-bit VA，并用
 * L2 的 2 MiB block descriptor 覆盖区域；同一份物理窗口同时建立低地址
 * 恒等映射和（KB_VMA_OFFSET != 0 时）TTBR1 高地址直接映射。
 *
 * 这些函数在 MMU 打开前以物理地址执行。平台描述符中的指针字段在链接时
 * 是高地址 VMA，因此建表前会按 vma_offset 转成物理地址。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "internal.h"
#include "../../platform/common/platform.h"

#define KB_AARCH64_TABLE_ENTRIES 512U
#define KB_AARCH64_BLOCK_SIZE    0x00200000ULL
#define KB_AARCH64_L0_SHIFT      39U
#define KB_AARCH64_L1_SHIFT      30U
#define KB_AARCH64_L2_SHIFT      21U

/* 页表必须 4 KiB 对齐。 */
uint64_t kb_aarch64_ttbr0_root[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr0_l1[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr1_root[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr1_l1[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_l2_pool[KB_AARCH64_MMU_MAX_L2_TABLES]
                           [KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);

STATIC_ASSERT(sizeof(kb_aarch64_ttbr0_root) == 4096U, "AArch64 L0 size");

#define KB_DESC_VALID       (1ULL << 0)
#define KB_DESC_TABLE       (1ULL << 1)
#define KB_DESC_BLOCK       (1ULL << 0)
#define KB_DESC_ATTR(index) ((uint64_t)(index) << 2)
#define KB_DESC_SH(share)   ((uint64_t)(share) << 8)
#define KB_DESC_AF          (1ULL << 10)
#define KB_DESC_PXN         (1ULL << 53)
#define KB_DESC_UXN         (1ULL << 54)

struct kb_mmu_l2_slot {
    uint64_t *table;
    uint32_t l1_index;
    uint8_t high;
    uint8_t used;
};

static struct kb_mmu_l2_slot g_l2_slots[KB_AARCH64_MMU_MAX_L2_TABLES];
static uint32_t g_l2_slot_count;

static uint64_t table_descriptor(const void *table)
{
    return (uint64_t)(uintptr_t)table | KB_DESC_VALID | KB_DESC_TABLE;
}

static uint64_t device_block(uint64_t physical)
{
    return physical | KB_DESC_BLOCK | KB_DESC_ATTR(1U) | KB_DESC_AF |
           KB_DESC_PXN | KB_DESC_UXN;
}

static uint64_t normal_block(uint64_t physical)
{
    return physical | KB_DESC_BLOCK | KB_DESC_ATTR(0U) | KB_DESC_SH(3U) |
           KB_DESC_AF;
}

static void zero_table(uint64_t *table)
{
    for (uint32_t i = 0U; i < KB_AARCH64_TABLE_ENTRIES; i++)
        table[i] = 0U;
}

static uint64_t *get_l2_table(bool high, uint32_t l1_index)
{
    for (uint32_t i = 0U; i < g_l2_slot_count; i++) {
        if (g_l2_slots[i].used != 0U && g_l2_slots[i].high == (uint8_t)high &&
            g_l2_slots[i].l1_index == l1_index)
            return g_l2_slots[i].table;
    }
    if (g_l2_slot_count >= KB_AARCH64_MMU_MAX_L2_TABLES)
        return NULL;

    uint64_t *table = kb_aarch64_l2_pool[g_l2_slot_count];
    zero_table(table);
    g_l2_slots[g_l2_slot_count].table = table;
    g_l2_slots[g_l2_slot_count].l1_index = l1_index;
    g_l2_slots[g_l2_slot_count].high = (uint8_t)high;
    g_l2_slots[g_l2_slot_count].used = 1U;
    g_l2_slot_count++;

    if (high)
        kb_aarch64_ttbr1_l1[l1_index] = table_descriptor(table);
    else
        kb_aarch64_ttbr0_l1[l1_index] = table_descriptor(table);
    return table;
}

static bool map_region(const struct kb_phys_region *region, bool device,
                       bool high, uint64_t vma_offset, uint32_t high_l0_index)
{
    uint64_t start;
    uint64_t end;

    if (region->size == 0U)
        return true;
    if (region->base > ~0ULL - region->size)
        return false;

    start = region->base & ~(KB_AARCH64_BLOCK_SIZE - 1U);
    end = region->base + region->size;
    if (end > ~0ULL - (KB_AARCH64_BLOCK_SIZE - 1U))
        return false;
    end = (end + KB_AARCH64_BLOCK_SIZE - 1U) &
          ~(KB_AARCH64_BLOCK_SIZE - 1U);
    if (end <= start)
        return false;

    for (uint64_t physical = start; physical < end;
         physical += KB_AARCH64_BLOCK_SIZE) {
        uint64_t address = high ? physical + vma_offset : physical;
        uint32_t l0_index;
        uint32_t l1_index;
        uint32_t l2_index;
        uint64_t *table;

        if (high && address < physical)
            return false;
        l0_index = (uint32_t)((address >> KB_AARCH64_L0_SHIFT) & 0x1FFULL);
        if (high) {
            if (l0_index != high_l0_index)
                return false;
        } else if (l0_index != 0U) {
            return false;
        }

        l1_index = (uint32_t)((address >> KB_AARCH64_L1_SHIFT) & 0x1FFULL);
        l2_index = (uint32_t)((address >> KB_AARCH64_L2_SHIFT) & 0x1FFULL);
        table = get_l2_table(high, l1_index);
        if (table == NULL)
            return false;
        table[l2_index] = device ? device_block(physical)
                                 : normal_block(physical);
    }
    return true;
}

static bool map_region_set(const struct kb_phys_region *regions,
                           uint32_t count, bool device, uint64_t vma_offset,
                           uint32_t high_l0_index)
{
    for (uint32_t i = 0U; i < count; i++) {
        if (!map_region(&regions[i], device, false, vma_offset,
                        high_l0_index))
            return false;
        if (vma_offset != 0U &&
            !map_region(&regions[i], device, true, vma_offset,
                        high_l0_index))
            return false;
    }
    return true;
}

static bool build_tables(uint64_t vma_offset)
{
    const struct kb_platform_desc *source = kb_platform_desc();
    uint32_t high_l0_index = (uint32_t)((vma_offset >> KB_AARCH64_L0_SHIFT) &
                                        0x1FFULL);

    if (source == NULL)
        return false;

    zero_table(kb_aarch64_ttbr0_root);
    zero_table(kb_aarch64_ttbr0_l1);
    zero_table(kb_aarch64_ttbr1_root);
    zero_table(kb_aarch64_ttbr1_l1);
    g_l2_slot_count = 0U;

    kb_aarch64_ttbr0_root[0] = table_descriptor(kb_aarch64_ttbr0_l1);
    if (vma_offset != 0U)
        kb_aarch64_ttbr1_root[high_l0_index] =
            table_descriptor(kb_aarch64_ttbr1_l1);

    /* 先 Normal 后 Device：若平台窗口在 2 MiB 边界上有意重叠，Device 优先。 */
    if (!map_region_set(source->normal_regions, source->normal_region_count,
                        false, vma_offset, high_l0_index))
        return false;
    if (!map_region_set(source->device_regions, source->device_region_count,
                        true, vma_offset, high_l0_index))
        return false;

    return (source->normal_region_count != 0U ||
            source->device_region_count != 0U);
}

static void load_translation_registers(uint64_t vma_offset)
{
    uint64_t mair = 0xFFULL; /* Attr0 Normal WB, Attr1 Device-nGnRnE */
    uint64_t tcr = 16ULL |          /* T0SZ = 16 (48-bit low VA) */
                   (1ULL << 8) |    /* IRGN0 = WB RA/WA */
                   (1ULL << 10) |   /* ORGN0 = WB RA/WA */
                   (3ULL << 12) |   /* SH0 = Inner Shareable */
                   (16ULL << 16) |  /* T1SZ = 16 (48-bit high VA) */
                   (1ULL << 24) |   /* IRGN1 = WB RA/WA */
                   (1ULL << 26) |   /* ORGN1 = WB RA/WA */
                   (3ULL << 28) |   /* SH1 = Inner Shareable */
                   (2ULL << 30) |   /* TG1 = 4 KiB */
                   (2ULL << 32);    /* IPS = 40-bit physical address */
    uint64_t ttbr0 = (uint64_t)(uintptr_t)kb_aarch64_ttbr0_root;
    uint64_t ttbr1;

    if (vma_offset == 0U) {
        tcr |= (1ULL << 23); /* EPD1: low-only model */
        ttbr1 = 0U;
    } else {
        tcr &= ~(1ULL << 23);
        ttbr1 = (uint64_t)(uintptr_t)kb_aarch64_ttbr1_root;
    }

    __asm__ volatile(
        "msr mair_el1, %0\n"
        "msr tcr_el1, %1\n"
        "msr ttbr0_el1, %2\n"
        "msr ttbr1_el1, %3\n"
        "isb\n"
        "dsb ish\n"
        "tlbi vmalle1\n"
        "dsb ish\n"
        "isb\n"
        :
        : "r"(mair), "r"(tcr), "r"(ttbr0), "r"(ttbr1)
        : "memory");
}

static void enable_translation(void)
{
    uint64_t sctlr;

    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    sctlr |= (1ULL << 0) | (1ULL << 2) | (1ULL << 12); /* M | C | I */
    __asm__ volatile("msr sctlr_el1, %0" : : "r"(sctlr) : "memory");
    __asm__ volatile("isb" ::: "memory");
}

void kb_aarch64_mmu_init_primary(uint64_t vma_offset)
{
    if (!build_tables(vma_offset)) {
        /* 建表失败：停机，避免跳到半成品映射的高地址。 */
        for (;;)
            __asm__ volatile("wfe");
    }

    __asm__ volatile("dsb ishst" ::: "memory");
    load_translation_registers(vma_offset);
    enable_translation();
}

void kb_aarch64_mmu_enable_existing(uint64_t vma_offset)
{
    load_translation_registers(vma_offset);
    enable_translation();
}
