/*
 * kb AArch64 最小 FDT 解析器。
 *
 * 只读取启动所需字段：/memory 的 reg、/cpus 下 CPU 节点的 reg、
 * /chosen 的 bootargs、/psci 的 method 及可选 function ID 属性。
 * 不做完整 DTS 解析，不分配内存；所有结果写入调用方提供的数组。
 */

#include "kb/config.h"
#include "kb/kb.h"
#include "internal.h"

#define KB_FDT_MAGIC        0xD00DFEEDU
#define KB_FDT_HEADER_SIZE  40U
#define KB_FDT_MAX_DEPTH    32U

#define KB_FDT_BEGIN_NODE 1U
#define KB_FDT_END_NODE   2U
#define KB_FDT_PROP       3U
#define KB_FDT_NOP        4U
#define KB_FDT_END        9U

enum kb_fdt_node_kind {
    KB_FDT_NODE_OTHER = 0,
    KB_FDT_NODE_ROOT,
    KB_FDT_NODE_CPUS,
    KB_FDT_NODE_CPU,
    KB_FDT_NODE_MEMORY,
    KB_FDT_NODE_CHOSEN,
    KB_FDT_NODE_PSCI
};

struct kb_fdt_parser {
    const uint8_t *base;
    uint32_t total_size;
    uint32_t off_struct;
    uint32_t struct_end;
    uint32_t off_strings;
    uint32_t size_strings;
    uint32_t cursor;

    uint32_t depth;
    uint8_t kinds[KB_FDT_MAX_DEPTH];

    uint32_t root_addr_cells;
    uint32_t root_size_cells;
    uint32_t cpus_addr_cells;

    struct kb_memory_region *regions;
    uint32_t region_cap;
    struct kb_cpu_info *cpus;
    uint32_t cpu_cap;
    uint32_t cpu_total;
    int32_t current_cpu_slot;

    struct kb_aarch64_fdt_info *info;
};

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t align4(uint32_t value)
{
    return (value + 3U) & ~3U;
}

static bool string_equal_literal(const uint8_t *a, const char *b)
{
    while (*a != 0U || *b != '\0') {
        if (*a != (uint8_t)*b)
            return false;
        a++;
        b++;
    }
    return true;
}

static bool string_has_prefix(const uint8_t *name, const char *prefix)
{
    const uint8_t *p = name;

    while (*prefix != '\0') {
        if (*p != (uint8_t)*prefix)
            return false;
        p++;
        prefix++;
    }
    return *p == '\0' || *p == (uint8_t)'@';
}

static const uint8_t *fdt_string(const struct kb_fdt_parser *p,
                                 uint32_t offset)
{
    const uint8_t *strings;
    uint32_t i;

    if (offset >= p->size_strings)
        return NULL;
    strings = p->base + p->off_strings;
    for (i = offset; i < p->size_strings; i++) {
        if (strings[i] == 0U)
            return strings + offset;
    }
    return NULL;
}

static bool read_cells(const uint8_t *value, uint32_t cells, uint64_t *out)
{
    uint64_t result = 0U;
    uint32_t i;

    if (cells == 0U || cells > 2U)
        return false;
    for (i = 0U; i < cells; i++)
        result = (result << 32) | (uint64_t)be32(value + i * 4U);
    *out = result;
    return true;
}

static enum kb_aarch64_fdt_status parse_property(
    struct kb_fdt_parser *p, const uint8_t *name, uint32_t length,
    const uint8_t *value)
{
    uint8_t kind = p->kinds[p->depth - 1U];

    if (kind == KB_FDT_NODE_ROOT) {
        if (string_equal_literal(name, "#address-cells") && length >= 4U) {
            p->root_addr_cells = be32(value);
            return KB_AARCH64_FDT_OK;
        }
        if (string_equal_literal(name, "#size-cells") && length >= 4U) {
            p->root_size_cells = be32(value);
            return KB_AARCH64_FDT_OK;
        }
        if (string_equal_literal(name, "model") && length > 0U &&
            value[length - 1U] == 0U) {
            p->info->model = (const char *)value;
        } else if (string_equal_literal(name, "compatible") && length > 0U &&
                   value[length - 1U] == 0U) {
            p->info->compatible = (const char *)value;
        }
        return KB_AARCH64_FDT_OK;
    }

    if (kind == KB_FDT_NODE_CPUS) {
        if (string_equal_literal(name, "#address-cells") && length >= 4U)
            p->cpus_addr_cells = be32(value);
        return KB_AARCH64_FDT_OK;
    }

    if (kind == KB_FDT_NODE_CPU) {
        if (string_equal_literal(name, "reg") && p->current_cpu_slot >= 0) {
            uint64_t mpidr;
            uint32_t cells = p->cpus_addr_cells;
            uint32_t expected = cells * 4U;

            if (length < expected)
                return KB_AARCH64_FDT_MALFORMED;
            if (!read_cells(value, cells, &mpidr))
                return KB_AARCH64_FDT_MALFORMED;
            p->cpus[p->current_cpu_slot].hardware_id = mpidr;
        }
        return KB_AARCH64_FDT_OK;
    }

    if (kind == KB_FDT_NODE_MEMORY) {
        uint32_t addr_cells = p->root_addr_cells;
        uint32_t size_cells = p->root_size_cells;
        uint32_t pair_bytes;
        uint32_t offset;

        if (!string_equal_literal(name, "reg"))
            return KB_AARCH64_FDT_OK;
        if (addr_cells == 0U || addr_cells > 2U || size_cells == 0U ||
            size_cells > 2U)
            return KB_AARCH64_FDT_MALFORMED;
        pair_bytes = (addr_cells + size_cells) * 4U;
        if (length % pair_bytes != 0U)
            return KB_AARCH64_FDT_MALFORMED;

        for (offset = 0U; offset < length; offset += pair_bytes) {
            uint64_t base;
            uint64_t size;
            uint32_t count = p->info->memory_count;

            if (!read_cells(value + offset, addr_cells, &base) ||
                !read_cells(value + offset + addr_cells * 4U, size_cells,
                            &size))
                return KB_AARCH64_FDT_MALFORMED;
            if (size == 0U)
                continue;
            if (count >= p->region_cap)
                return KB_AARCH64_FDT_TOO_MANY_REGIONS;
            p->regions[count].base = base;
            p->regions[count].size = size;
            p->regions[count].type = KB_MEMORY_USABLE;
            p->regions[count].flags = KB_MEMORY_FLAG_NONE;
            p->info->memory_count = count + 1U;
        }
        return KB_AARCH64_FDT_OK;
    }

    if (kind == KB_FDT_NODE_CHOSEN) {
        if (string_equal_literal(name, "bootargs") && length > 0U) {
            if (value[length - 1U] != 0U)
                return KB_AARCH64_FDT_MALFORMED;
            p->info->cmdline = (const char *)value;
        }
        return KB_AARCH64_FDT_OK;
    }

    if (kind == KB_FDT_NODE_PSCI) {
        if (string_equal_literal(name, "method")) {
            if (string_equal_literal(value, "hvc"))
                p->info->psci_method = KB_AARCH64_PSCI_HVC;
            else if (string_equal_literal(value, "smc"))
                p->info->psci_method = KB_AARCH64_PSCI_SMC;
            else
                p->info->psci_method = KB_AARCH64_PSCI_NONE;
        } else if (string_equal_literal(name, "cpu_on") && length >= 4U) {
            p->info->psci_cpu_on = (uint64_t)be32(value);
        } else if (string_equal_literal(name, "system_off") &&
                   length >= 4U) {
            p->info->psci_system_off = (uint64_t)be32(value);
        } else if (string_equal_literal(name, "system_reset") &&
                   length >= 4U) {
            p->info->psci_system_reset = (uint64_t)be32(value);
        }
        return KB_AARCH64_FDT_OK;
    }

    return KB_AARCH64_FDT_OK;
}

static enum kb_aarch64_fdt_status begin_node(struct kb_fdt_parser *p)
{
    uint32_t name_start = p->cursor;
    uint32_t name_end;
    uint32_t parent_kind;
    uint8_t kind = KB_FDT_NODE_OTHER;

    if (name_start >= p->struct_end)
        return KB_AARCH64_FDT_TRUNCATED;
    name_end = name_start;
    while (name_end < p->struct_end && p->base[name_end] != 0U)
        name_end++;
    if (name_end >= p->struct_end)
        return KB_AARCH64_FDT_MALFORMED;
    p->cursor = align4(name_end + 1U);
    if (p->cursor > p->struct_end)
        return KB_AARCH64_FDT_TRUNCATED;

    if (p->depth >= KB_FDT_MAX_DEPTH)
        return KB_AARCH64_FDT_MALFORMED;

    if (p->depth == 0U) {
        kind = KB_FDT_NODE_ROOT;
    } else {
        parent_kind = p->kinds[p->depth - 1U];
        if (parent_kind == KB_FDT_NODE_ROOT) {
            const uint8_t *name = p->base + name_start;

            if (string_has_prefix(name, "cpus"))
                kind = KB_FDT_NODE_CPUS;
            else if (string_has_prefix(name, "memory"))
                kind = KB_FDT_NODE_MEMORY;
            else if (string_equal_literal(name, "chosen"))
                kind = KB_FDT_NODE_CHOSEN;
            else if (string_equal_literal(name, "psci"))
                kind = KB_FDT_NODE_PSCI;
        } else if (parent_kind == KB_FDT_NODE_CPUS) {
            const uint8_t *name = p->base + name_start;

            /* /cpus 可能还有 cpu-map 等辅助节点，只把 cpu / cpu@N 当作 CPU。 */
            if (string_has_prefix(name, "cpu")) {
                uint32_t slot = p->cpu_total++;

                kind = KB_FDT_NODE_CPU;
                if (slot < p->cpu_cap) {
                    p->cpus[slot].id = slot;
                    p->cpus[slot].flags = 0U;
                    p->cpus[slot].hardware_id = 0U;
                    p->current_cpu_slot = (int32_t)slot;
                    p->info->cpu_count = slot + 1U;
                } else {
                    p->current_cpu_slot = -1;
                }
            }
        }
    }
    if (kind == KB_FDT_NODE_PSCI)
        p->info->psci_present = 1U;

    p->kinds[p->depth] = kind;
    p->depth++;
    return KB_AARCH64_FDT_OK;
}

enum kb_aarch64_fdt_status kb_aarch64_fdt_parse(
    const void *fdt, struct kb_memory_region *regions, uint32_t region_cap,
    struct kb_cpu_info *cpus, uint32_t cpu_cap,
    struct kb_aarch64_fdt_info *info)
{
    struct kb_fdt_parser p;
    const uint8_t *base = (const uint8_t *)fdt;
    uint32_t totalsize;
    uint32_t off_struct;
    uint32_t off_strings;
    uint32_t size_struct;
    uint32_t size_strings;

    if (base == NULL || info == NULL)
        return KB_AARCH64_FDT_BAD_MAGIC;
    if (be32(base) != KB_FDT_MAGIC)
        return KB_AARCH64_FDT_BAD_MAGIC;
    totalsize = be32(base + 4U);
    if (totalsize < KB_FDT_HEADER_SIZE)
        return KB_AARCH64_FDT_TRUNCATED;

    off_struct = be32(base + 8U);
    off_strings = be32(base + 12U);
    size_strings = be32(base + 32U);
    size_struct = be32(base + 36U);
    if ((uint64_t)off_struct + (uint64_t)size_struct > (uint64_t)totalsize ||
        (uint64_t)off_strings + (uint64_t)size_strings >
            (uint64_t)totalsize ||
        size_struct < 4U)
        return KB_AARCH64_FDT_TRUNCATED;

    info->total_size = (uint64_t)totalsize;
    info->cmdline = NULL;
    info->model = NULL;
    info->compatible = NULL;
    info->psci_method = KB_AARCH64_PSCI_NONE;
    info->psci_present = 0U;
    info->psci_cpu_on = 0U;
    info->psci_system_off = 0U;
    info->psci_system_reset = 0U;
    info->cpu_count = 0U;
    info->memory_count = 0U;

    p.base = base;
    p.total_size = totalsize;
    p.off_struct = off_struct;
    p.struct_end = off_struct + size_struct;
    p.off_strings = off_strings;
    p.size_strings = size_strings;
    p.cursor = off_struct;
    p.depth = 0U;
    p.root_addr_cells = 2U;
    p.root_size_cells = 1U;
    p.cpus_addr_cells = 1U;
    p.regions = regions;
    p.region_cap = region_cap;
    p.cpus = cpus;
    p.cpu_cap = cpu_cap;
    p.cpu_total = 0U;
    p.current_cpu_slot = -1;
    p.info = info;

    for (;;) {
        uint32_t token;
        enum kb_aarch64_fdt_status status;

        if (p.cursor > p.struct_end || p.struct_end - p.cursor < 4U)
            return KB_AARCH64_FDT_TRUNCATED;
        token = be32(base + p.cursor);
        p.cursor += 4U;

        switch (token) {
        case KB_FDT_BEGIN_NODE:
            status = begin_node(&p);
            if (status != KB_AARCH64_FDT_OK)
                return status;
            break;
        case KB_FDT_END_NODE:
            if (p.depth == 0U)
                return KB_AARCH64_FDT_MALFORMED;
            p.depth--;
            break;
        case KB_FDT_PROP: {
            uint32_t length;
            uint32_t name_offset;
            const uint8_t *name;
            const uint8_t *value;
            uint32_t end;

            if (p.depth == 0U || p.struct_end - p.cursor < 8U)
                return KB_AARCH64_FDT_MALFORMED;
            length = be32(base + p.cursor);
            name_offset = be32(base + p.cursor + 4U);
            p.cursor += 8U;
            if ((uint64_t)p.cursor + (uint64_t)length > (uint64_t)p.struct_end)
                return KB_AARCH64_FDT_TRUNCATED;
            value = base + p.cursor;
            end = p.cursor + length;
            p.cursor = align4(end);
            if (p.cursor > p.struct_end)
                return KB_AARCH64_FDT_TRUNCATED;
            name = fdt_string(&p, name_offset);
            if (name == NULL)
                return KB_AARCH64_FDT_MALFORMED;
            status = parse_property(&p, name, length, value);
            if (status != KB_AARCH64_FDT_OK)
                return status;
            break;
        }
        case KB_FDT_NOP:
            break;
        case KB_FDT_END:
            if (p.depth != 0U)
                return KB_AARCH64_FDT_MALFORMED;
            return KB_AARCH64_FDT_OK;
        default:
            return KB_AARCH64_FDT_MALFORMED;
        }
    }
}
