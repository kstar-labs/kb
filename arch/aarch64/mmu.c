/*
 * kb AArch64 初始页表与 MMU 切换。
 *
 * 第一版只服务 QEMU virt 的 4 KiB granule / 48-bit VA：
 *   - TTBR0：低地址恒等映射
 *       0x00000000 .. 0x40000000  Device-nGnRnE
 *       0x40000000 .. 0x80000000  Normal write-back
 *   - TTBR1（仅 KB_VMA_OFFSET != 0）：把同样物理范围映射到
 *       [KB_VMA_OFFSET, KB_VMA_OFFSET + 2 GiB)
 *
 * 使用 L0 -> L1 -> L2 的 2 MiB block descriptor，因此 KB_VMA_OFFSET 只需
 * 2 MiB 对齐；非 1 GiB 对齐时会跨 3 个 L1/L2 窗口。
 *
 * 这些函数在 MMU 打开前以物理地址执行。C 代码通过 PC 相对寻址访问 BSS
 * 中的页表数组，此时得到的数组地址就是物理地址；函数内不做任何全局
 * 绝对符号访问。打开 MMU 后函数仍从低地址恒等映射继续执行并返回。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "internal.h"

#define KB_AARCH64_TABLE_ENTRIES 512U
#define KB_AARCH64_BLOCK_SIZE    0x00200000ULL
#define KB_AARCH64_RAM_BASE      0x40000000ULL

/* 页表必须 4 KiB 对齐。 */
uint64_t kb_aarch64_ttbr0_root[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr0_l1[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr0_l2_device[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr0_l2_normal[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);

uint64_t kb_aarch64_ttbr1_root[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr1_l1[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr1_l2_0[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr1_l2_1[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);
uint64_t kb_aarch64_ttbr1_l2_2[KB_AARCH64_TABLE_ENTRIES] ALIGNED(4096);

STATIC_ASSERT(sizeof(kb_aarch64_ttbr0_root) == 4096U, "AArch64 L0 size");
STATIC_ASSERT(sizeof(kb_aarch64_ttbr0_l2_device) == 4096U,
              "AArch64 L2 size");

#define KB_DESC_VALID       (1ULL << 0)
#define KB_DESC_TABLE       (1ULL << 1)
#define KB_DESC_BLOCK       (1ULL << 0)
#define KB_DESC_ATTR(index) ((uint64_t)(index) << 2)
#define KB_DESC_SH(share)   ((uint64_t)(share) << 8)
#define KB_DESC_AF          (1ULL << 10)
#define KB_DESC_PXN         (1ULL << 53)
#define KB_DESC_UXN         (1ULL << 54)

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

static void build_low_tables(void)
{
    zero_table(kb_aarch64_ttbr0_root);
    zero_table(kb_aarch64_ttbr0_l1);
    zero_table(kb_aarch64_ttbr0_l2_device);
    zero_table(kb_aarch64_ttbr0_l2_normal);

    kb_aarch64_ttbr0_root[0] = table_descriptor(kb_aarch64_ttbr0_l1);
    kb_aarch64_ttbr0_l1[0] = table_descriptor(kb_aarch64_ttbr0_l2_device);
    kb_aarch64_ttbr0_l1[1] = table_descriptor(kb_aarch64_ttbr0_l2_normal);

    for (uint32_t i = 0U; i < KB_AARCH64_TABLE_ENTRIES; i++) {
        uint64_t offset = (uint64_t)i * KB_AARCH64_BLOCK_SIZE;

        kb_aarch64_ttbr0_l2_device[i] = device_block(offset);
        kb_aarch64_ttbr0_l2_normal[i] =
            normal_block(KB_AARCH64_RAM_BASE + offset);
    }
}

static void build_high_tables(uint64_t vma_offset)
{
    uint32_t l0_index = (uint32_t)((vma_offset >> 39) & 0x1FFULL);
    uint32_t l1_index = (uint32_t)((vma_offset >> 30) & 0x1FFULL);
    uint32_t l2_index = (uint32_t)((vma_offset >> 21) & 0x1FFULL);

    zero_table(kb_aarch64_ttbr1_root);
    zero_table(kb_aarch64_ttbr1_l1);
    zero_table(kb_aarch64_ttbr1_l2_0);
    zero_table(kb_aarch64_ttbr1_l2_1);
    zero_table(kb_aarch64_ttbr1_l2_2);

    kb_aarch64_ttbr1_root[l0_index] = table_descriptor(kb_aarch64_ttbr1_l1);

    if (l2_index == 0U) {
        kb_aarch64_ttbr1_l1[l1_index] =
            table_descriptor(kb_aarch64_ttbr1_l2_0);
        kb_aarch64_ttbr1_l1[(l1_index + 1U) & 0x1FFU] =
            table_descriptor(kb_aarch64_ttbr1_l2_1);

        for (uint32_t i = 0U; i < KB_AARCH64_TABLE_ENTRIES; i++) {
            uint64_t offset = (uint64_t)i * KB_AARCH64_BLOCK_SIZE;

            kb_aarch64_ttbr1_l2_0[i] = device_block(offset);
            kb_aarch64_ttbr1_l2_1[i] =
                normal_block(KB_AARCH64_RAM_BASE + offset);
        }
        return;
    }

    kb_aarch64_ttbr1_l1[l1_index] = table_descriptor(kb_aarch64_ttbr1_l2_0);
    kb_aarch64_ttbr1_l1[(l1_index + 1U) & 0x1FFU] =
        table_descriptor(kb_aarch64_ttbr1_l2_1);
    kb_aarch64_ttbr1_l1[(l1_index + 2U) & 0x1FFU] =
        table_descriptor(kb_aarch64_ttbr1_l2_2);

    for (uint32_t i = l2_index; i < KB_AARCH64_TABLE_ENTRIES; i++) {
        kb_aarch64_ttbr1_l2_0[i] =
            device_block((uint64_t)(i - l2_index) * KB_AARCH64_BLOCK_SIZE);
    }

    for (uint32_t i = 0U; i < l2_index; i++) {
        kb_aarch64_ttbr1_l2_1[i] =
            device_block((uint64_t)(KB_AARCH64_TABLE_ENTRIES - l2_index + i) *
                         KB_AARCH64_BLOCK_SIZE);
    }

    for (uint32_t i = l2_index; i < KB_AARCH64_TABLE_ENTRIES; i++) {
        kb_aarch64_ttbr1_l2_1[i] =
            normal_block(KB_AARCH64_RAM_BASE +
                         (uint64_t)(i - l2_index) * KB_AARCH64_BLOCK_SIZE);
    }

    for (uint32_t i = 0U; i < l2_index; i++) {
        kb_aarch64_ttbr1_l2_2[i] =
            normal_block(KB_AARCH64_RAM_BASE +
                         (uint64_t)(KB_AARCH64_TABLE_ENTRIES - l2_index + i) *
                             KB_AARCH64_BLOCK_SIZE);
    }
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
    build_low_tables();
    if (vma_offset != 0U)
        build_high_tables(vma_offset);

    __asm__ volatile("dsb ishst" ::: "memory");
    load_translation_registers(vma_offset);
    enable_translation();
}

void kb_aarch64_mmu_enable_existing(uint64_t vma_offset)
{
    load_translation_registers(vma_offset);
    enable_translation();
}
