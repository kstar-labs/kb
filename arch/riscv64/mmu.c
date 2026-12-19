/*
 * kb RISC-V 64 初始页表（Sv39）。
 *
 * 页表内容来自 platform profile 的 normal/device 窗口：
 *   - 低地址恒等映射；
 *   - KB_VMA_OFFSET != 0 时再建立高地址直接映射。
 * 使用 4 KiB 页、2 MiB megapage（level-1 leaf），一个 satp root 表同时覆盖
 * 低/高地址。分页前执行，地址通过 PC 相对寻址获得物理地址。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "internal.h"
#include "../../platform/common/platform.h"

#define KB_RV_PTE_ENTRIES 512U
#define KB_RV_PAGE_SIZE   0x1000ULL
#define KB_RV_MEGAPAGE    0x200000ULL

#define KB_RV_PTE_V (1ULL << 0)
#define KB_RV_PTE_R (1ULL << 1)
#define KB_RV_PTE_W (1ULL << 2)
#define KB_RV_PTE_X (1ULL << 3)
#define KB_RV_PTE_G (1ULL << 5)
#define KB_RV_PTE_A (1ULL << 6)
#define KB_RV_PTE_D (1ULL << 7)
#define KB_RV_PTE_PPN_SHIFT 10U
#define KB_RV_SATP_MODE_SV39 (8ULL << 60)

uint64_t kb_riscv64_page_table_root[KB_RV_PTE_ENTRIES] ALIGNED(4096);
static uint64_t g_l1_pool[KB_RISCV64_MMU_MAX_L1_TABLES][KB_RV_PTE_ENTRIES]
    ALIGNED(4096);
static uint32_t g_l1_used;

STATIC_ASSERT(sizeof(kb_riscv64_page_table_root) == 4096U,
              "RISC-V root table size");

static uint64_t leaf_pte(uint64_t physical, bool device)
{
    uint64_t flags = KB_RV_PTE_V | KB_RV_PTE_R | KB_RV_PTE_W |
                     KB_RV_PTE_G | KB_RV_PTE_A | KB_RV_PTE_D;

    if (!device)
        flags |= KB_RV_PTE_X;
    return ((physical >> 12) << KB_RV_PTE_PPN_SHIFT) | flags;
}

static uint64_t table_pte(const void *table)
{
    return (((uint64_t)(uintptr_t)table >> 12) << KB_RV_PTE_PPN_SHIFT) |
           KB_RV_PTE_V;
}

static void zero_table(uint64_t *table)
{
    for (uint32_t i = 0U; i < KB_RV_PTE_ENTRIES; i++)
        table[i] = 0U;
}

static uint64_t *get_l1_table(uint32_t l2_index)
{
    uint64_t entry = kb_riscv64_page_table_root[l2_index];

    if ((entry & KB_RV_PTE_V) != 0U)
        return (uint64_t *)(uintptr_t)((entry >> KB_RV_PTE_PPN_SHIFT) << 12);
    if (g_l1_used >= KB_RISCV64_MMU_MAX_L1_TABLES)
        return NULL;

    uint64_t *table = g_l1_pool[g_l1_used++];
    zero_table(table);
    kb_riscv64_page_table_root[l2_index] = table_pte(table);
    return table;
}

static bool map_region(const struct kb_phys_region *region, bool device,
                       bool high, uint64_t vma_offset)
{
    uint64_t start;
    uint64_t end;

    if (region->size == 0U)
        return true;
    if (region->base > ~0ULL - region->size)
        return false;

    start = region->base & ~(KB_RV_MEGAPAGE - 1U);
    end = region->base + region->size;
    if (end > ~0ULL - (KB_RV_MEGAPAGE - 1U))
        return false;
    end = (end + KB_RV_MEGAPAGE - 1U) & ~(KB_RV_MEGAPAGE - 1U);
    if (end <= start)
        return false;

    for (uint64_t physical = start; physical < end;
         physical += KB_RV_MEGAPAGE) {
        uint64_t address = high ? physical + vma_offset : physical;
        uint32_t l2_index;
        uint32_t l1_index;
        uint64_t *l1;

        if (high && address < physical)
            return false;
        l2_index = (uint32_t)((address >> 30) & 0x1FFULL);
        l1_index = (uint32_t)((address >> 21) & 0x1FFULL);
        l1 = get_l1_table(l2_index);
        if (l1 == NULL)
            return false;
        l1[l1_index] = leaf_pte(physical, device);
    }
    return true;
}

static bool map_regions(const struct kb_phys_region *regions, uint32_t count,
                        bool device, uint64_t vma_offset)
{
    for (uint32_t i = 0U; i < count; i++) {
        if (!map_region(&regions[i], device, false, vma_offset))
            return false;
        if (vma_offset != 0U &&
            !map_region(&regions[i], device, true, vma_offset))
            return false;
    }
    return true;
}

static bool build_tables(uint64_t vma_offset)
{
    const struct kb_platform_desc *platform = kb_platform_desc();

    if (platform == NULL)
        return false;

    zero_table(kb_riscv64_page_table_root);
    g_l1_used = 0U;

    if (!map_regions(platform->normal_regions, platform->normal_region_count,
                     false, vma_offset))
        return false;
    if (!map_regions(platform->device_regions, platform->device_region_count,
                     true, vma_offset))
        return false;

    return (platform->normal_region_count != 0U ||
            platform->device_region_count != 0U);
}

static void write_satp(void)
{
    uint64_t root = (uint64_t)(uintptr_t)kb_riscv64_page_table_root;
    uint64_t satp = KB_RV_SATP_MODE_SV39 | (root >> 12);

    __asm__ volatile(
        "fence rw, rw\n"
        "csrw satp, %0\n"
        "sfence.vma\n"
        :
        : "r"(satp)
        : "memory");
}

void kb_riscv64_mmu_init_primary(uint64_t vma_offset)
{
    if (!build_tables(vma_offset)) {
        for (;;)
            __asm__ volatile("wfi");
    }
    write_satp();
}

void kb_riscv64_mmu_enable_existing(uint64_t vma_offset)
{
    (void)vma_offset;
    write_satp();
}
