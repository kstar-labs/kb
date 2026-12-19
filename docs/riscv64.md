# kb RISC-V 64 / QEMU virt 架构设计

状态：**已实现**（QEMU virt RV64；S-mode；Sv39 low/high VMA；SBI HSM SMP；SBI SRST）。本文给出 kb 支持 RISC-V 64（RV64）的第一版设计，目标是 QEMU `virt` + OpenSBI 之后的 S-mode。实现时坚持两条既定原则：

1. **platform-first**：板级/SoC 静态资源放 `platform/`，架构通用实现放 `arch/`；
2. **运行时不解析 DTS**：开发者或工具阅读 DTS 后填写 platform profile；
   firmware 传入的 DTB 只作为原始指针透传。

第一版只做 QEMU `virt`，不引入 M-mode、真实板卡、AIA、Sv48/Sv57、运行期 DTS/ACPI、
KASLR 或完整驱动框架。

> **实现状态**：当前实现位于 `platform/qemu-virt-riscv64/platform.c`、
> `arch/riscv64/`、`include/kb/riscv64.h`、`linker/kb_boot_riscv64.ld` 和
> `tests/riscv64-smoke/`。已用 QEMU `virt` + OpenSBI 验证 raw binary 启动、
> 低/高 VMA、非 1 GiB 对齐 high VMA、SBI HSM 启动 CPU1、SBI SRST 关机。
> `make smoke-riscv64` 可重复运行。

## 1. 目标与边界

### 1.1 必须满足

- QEMU `virt`，RV64，S-mode；
- OpenSBI 作为 M-mode 固件，kb 不实现 M-mode 或 SBI 服务端；
- 入口遵循 SBI 约定：`a0 = boot hartid`，`a1 = DTB 物理地址`；
- 使用静态 platform profile 提供内存窗口、CPU 列表、UART、电源策略；
- 使用 SBI HSM 启动 AP，SBI SRST 做关机/复位；
- 早期调试使用 QEMU virt 的 NS16550A；
- 支持 low VMA（identity）和 high VMA（Sv39）；
- 保持现有公共 ABI 不变：
  `struct kb_boot_info`、`kb_payload_entry()`、`kb_cpu_start()`、
  `kb_system_poweroff()`、`kb_system_reset()`、`kb_debug_*()`；
- 不依赖 `kt`、`km`、`ks`，只依赖 `ktypes`。

### 1.2 第一版不做

- M-mode 固件、SBI 服务端实现；
- 真实板卡、U-Boot `go`/`booti` 之外的启动链；
- Sv48/Sv57、KASLR/运行期重定位；
- 运行期 DTS/ACPI 解析；
- PLIC/AIA、定时器、块设备等驱动（由 payload 负责）；
- SBI 控制台作为主调试后端（保留为后续选项）；
- H 扩展、虚拟化、AIA、compat 旧 SBI 0.1。

### 1.3 可以复用的现有能力

- `platform/common/platform.h` 的平台描述符、物理窗口、console/power 类型；
- AArch64 已经实现的 8250/DW8250 调试寄存器访问方式（建议抽到
  `platform/common` 共享）；
- AArch64 的 AP mailbox 思路、pre-MMU 物理别名方案、linker 断言结构；
- 单头生成器对多架构的隔离方式（新增 `__riscv && __riscv_xlen == 64` 组）；
- `tests/` 下的 QEMU smoke 测试模式。

## 2. QEMU virt / OpenSBI 关键事实

QEMU `virt`（当前默认 OpenSBI）常用布局：

| 项目 | 值/说明 |
|---|---|
| RAM 基址 | `0x80000000` |
| OpenSBI 保留区 | `0x80000000..0x801FFFFF`（2 MiB） |
| 第一阶段负载入口 | `0x80200000` |
| 调试 UART | NS16550A，`0x10000000`，`reg-shift = 0` |
| PLIC | `0x0C000000`（第一版不使用） |
| CLINT | `0x02000000`（第一版不使用） |
| 入口寄存器 | `a0 = boot hartid`，`a1 = DTB 物理地址` |

QEMU/OpenSBI 启动第二阶段时：

- 运行在 S-mode；
- 关闭中断是 SBI 入口的常见约定，kb 入口再显式清 `sie`/`sip`；
- `satp` 为 0（MMU 关闭）；
- 不能假设 hartid 一定从 0 开始，也不应在 S-mode 直接读 `mhartid`；
- boot hartid 必须保存 `a0`；AP 的 hartid 由 SBI HSM 入口再次放进 `a0`。

## 3. SBI 使用范围

kb 只作为 SBI client，使用以下扩展：

```text
BASE  EID=0x10        get_spec_version / probe_extension
HSM   EID=0x48534D    hart_start / hart_get_status
SRST  EID=0x53525354  reset
```

调用约定：

```text
a7 = EID
a6 = FID
a0..a5 = 参数
ecall
返回：a0 = error，a1 = value
```

第一版需要的调用：

```text
BASE.probe_extension(HSM)
BASE.probe_extension(SRST)
HSM.hart_start(hartid, start_addr, opaque)
HSM.hart_get_status(hartid)         // 可选诊断
SRST.reset(type, reason)
```

SRST 类型：

```text
0 = SHUTDOWN
1 = COLD_REBOOT
2 = WARM_REBOOT
reason 0 = NONE
```

错误映射：

- `SBI_SUCCESS` -> `KB_OK`；
- `SBI_ERR_NOT_SUPPORTED` / `SBI_ERR_DENIED` -> `KB_ERR_UNSUPPORTED`；
- `SBI_ERR_INVALID_PARAM` -> `KB_ERR_ARGUMENT`；
- `SBI_ERR_ALREADY_AVAILABLE` 对 `kb_cpu_start()` 可视为请求已满足；
- SRST 失败或扩展不可用时，关机/复位退化为 `wfi` 循环。

## 4. 目录与文件结构

建议新增：

```text
platform/qemu-virt-riscv64/
└── platform.c              # QEMU virt RV64 静态 profile

arch/riscv64/
├── entry.S                 # BSP/AP 入口、栈/BSS、MMU 切换
├── trap.S                  # 最小 S-mode trap 入口与 fatal 转储
├── boot.c                  # boot info 构造、BSP handoff
├── mmu.c                   # Sv39 初始页表与 satp 切换
├── sbi.c                   # SBI BASE/HSM/SRST 调用封装
├── ap.c                    # kb_cpu_start、mailbox、AP C 入口
├── debug.c                 # 调试接口封装（console 后端可共享）
├── power.c                 # SBI SRST 关机/复位
└── internal.h

include/kb/riscv64.h        # RV64 arch_state
linker/kb_boot_riscv64.ld   # RV64 boot linker fragment
tests/riscv64-smoke/        # QEMU virt RV64 smoke payload/矩阵
```

建议在实现 RV64 时把当前 `arch/aarch64/debug.c` 中的 PL011/8250 寄存器访问
抽到 `platform/common/console.c`，AArch64 和 RISC-V 共用；x86_64 的 COM1
仍保留在 `arch/x86_64/debug.c`。如果第一阶段不想改动 AArch64，也可以先复制
8250 后端，但最终应收敛到平台公共层。

## 5. platform profile：qemu-virt-riscv64

新增平台选择值：

```c
#define KB_PLATFORM_QEMU_VIRT_RISCV64 4U
```

默认 RAM 配置按架构区分：

```c
#if defined(__riscv) && __riscv_xlen == 64
#define KB_CONFIG_PLATFORM_RAM_BASE 0x80000000ULL
#else
#define KB_CONFIG_PLATFORM_RAM_BASE 0x40000000ULL   /* QEMU AArch64 默认 */
#endif
#define KB_CONFIG_PLATFORM_RAM_SIZE 0x10000000ULL
```

`platform/qemu-virt-riscv64/platform.c` 建议填写：

```text
name        = "qemu-virt"
console     = 8250, base 0x10000000, reg_shift 0
power_kind  = KB_PLATFORM_POWER_SBI
cpu_count   = KB_CONFIG_CPU_COUNT
cpu_hw_base = 0
cpu_hw_stride = 1                 # QEMU virt hartid 连续
normal_regions = { [0x80000000, RAM_SIZE] }
device_regions = { [0x00000000, 0x80000000] }
memory_regions:
  [0x80200000, RAM_END)   KB_MEMORY_USABLE
  [0x80000000, 0x200000)  KB_MEMORY_RESERVED   # OpenSBI
```

说明：

- QEMU virt 的 RAM 从 `0x80000000` 开始，OpenSBI 占用前 2 MiB；
- 内核默认链接/加载到 `0x80200000`；
- device 窗口 `0..0x80000000` 覆盖 UART、PLIC、CLINT、virtio MMIO 等；
- platform profile 是静态数据，不依赖 DTB；
- `memory_regions` 中不要把 OpenSBI 保留区标为 usable；
- QEMU 的 hartid 在 `-smp N` 下是连续的 `0..N-1`；第一版 profile 用
  `cpu_hw_base/cpu_hw_stride` 表达，后续真实板卡如果 hartid 不连续，再扩展
  为显式的 CPU/hartid 表。

配置建议：

```text
KB_CONFIG_PLATFORM=KB_PLATFORM_QEMU_VIRT_RISCV64
KB_CONFIG_CPU_COUNT=2/4          # 与 QEMU -smp 一致
KB_CONFIG_PLATFORM_RAM_BASE=0x80000000
KB_CONFIG_PLATFORM_RAM_SIZE=0x10000000
```

## 6. 地址空间与 MMU

### 6.1 地址模型

沿用现有模型：

```text
KB_LOAD_BASE  = 0x80200000
KB_VMA_OFFSET = 0x0000000000000000      # low VMA
KB_VMA_OFFSET = 0xffffffc000000000      # high VMA（Sv39 高半区起点）
```

高地址模式下：

```text
VA = PA + KB_VMA_OFFSET
kernel VMA = 0xffffffc080200000
```

`KB_LOAD_BASE`、`KB_VMA_OFFSET` 由 target 的 linker `--defsym` 和编译期配置提供。
`KB_VMA_OFFSET` 必须 2 MiB 对齐；第一版只支持 Sv39，固定 39-bit VA。

### 6.2 Sv39 初始页表

第一版采用：

```text
Sv39，4 KiB 页，2 MiB megapage（level-1 leaf）
一个 satp root 表，包含低地址和高地址映射
```

页表层级：

- level 2（root）：`VA[38:30]`，每个表项覆盖 1 GiB；
- level 1（leaf）：`VA[29:21]`，2 MiB megapage；
- level 0：第一版不使用。

映射内容：

- 低地址恒等映射：物理机窗口 `normal_regions` / `device_regions`；
- 高地址直接映射（`KB_VMA_OFFSET != 0`）：同样物理窗口映射到
  `PA + KB_VMA_OFFSET`；
- 一个 root 表可同时包含低地址和高地址的 level-2 表项，因此不需要
  AArch64 的 TTBR0/TTBR1 双根。

PTE 基本位：

```text
V=1, R=1, W=1, X=1/0, U=0, G=1, A=1, D=1
```

- normal 窗口：`R/W/X` 打开；
- device 窗口：`R/W` 打开，`X` 关闭；
- 初版不依赖 Svpbmt；device/normal 的强/弱内存属性由平台 PMA 决定，
  页表只区分可执行性；
- 所有叶表项预先置 `A/D`，避免依赖硬件 A/D 更新。

satp 格式：

```text
MODE = 8                  # Sv39
PPN  = root_pa >> 12
satp = (8ULL << 60) | (root_pa >> 12)
```

打开 MMU 后的顺序：

```text
写 PTE → fence/fence.i 视需要 → csrw satp → sfence.vma → isb 等同步
```

### 6.3 MMU 切换流程

```text
OpenSBI 跳到物理地址入口（MMU off，satp=0）
  → 保存 a0/a1；清 sie/sip；使用物理启动栈
  → 清 BSS（使用 __kb_pa_* 物理别名）
  → 在物理地址下用 platform normal/device 窗口构建页表
  → 写 satp，sfence.vma
  → 跳到高 VMA 的 continuation
  → 设置高地址栈、gp、stvec
  → 调用 C 侧 bootstrap
```

低地址模式不跳高地址，但仍在同一流程完成后进入 C。

### 6.4 分页前 C 代码注意点

- 与 AArch64 一样，分页前执行的 C 函数（`mmu.c`）必须只使用 PC 相对寻址；
- platform 描述的 `normal_regions` / `device_regions` 使用内联数组，避免在
  分页前通过高 VMA 指针字段访问；
- 启动汇编访问绝对物理符号时使用 linker fragment 提供的 `__kb_pa_*`，
  必要时通过 PC 相对 literal pool 装载 64 位绝对地址；
- `__kb_pa_*` 的低物理地址与高 VMA 代码的 PC 相对范围可能不匹配，不能直接用
  `la` 访问高 VMA 绝对符号；这与 AArch64 使用 `ldr =__kb_pa_*` 的原因相同；
- 建议 CFLAGS：`-mcmodel=medany -fno-pic -fno-pie`，并正确处理
  RISC-V GP/small data（见第 8 节）；
- 如果启用 RISC-V 链接松弛，必须保证分页前代码不依赖松弛后的绝对地址假设；
  第一版可以优先使用 `-mno-relax` 验证，再决定是否开启。

## 7. Linker fragment：linker/kb_boot_riscv64.ld

所需输入符号：

```text
KB_LOAD_BASE       物理加载基址
KB_VMA_OFFSET      VA - PA
_skernel           VMA 镜像起点
_edata / _ebss     data/BSS VMA 末尾
__bss_start/__bss_end
KB_PHYS_MAP_BASE/END   初始物理映射范围
__global_pointer$      如使用 GCC small data/GP 约定
```

输出段：

```ld
.kb.boot.text : AT(KB_LOAD_BASE)
{
    KEEP(*(.text.boot))
}

.kb.boot.data : AT(ALIGN(LOADADDR(.kb.boot.text) + SIZEOF(.kb.boot.text), 0x1000))
{
    KEEP(*(.data.boot))
}
```

第一版不定义 RISC-V Linux Image header。镜像以 raw binary 形式直接放在
`KB_LOAD_BASE`，入口在文件开头；QEMU/OpenSBI 直接把物理入口 `0x80200000`
交给第二阶段。

需要的物理别名：

```text
__kb_pa_entry
__kb_pa_ap_entry
__kb_pa_trap_entry
__kb_pa_bss_start
__kb_pa_bss_end
__kb_pa_boot_stacks
__kb_pa_boot_stack_top
__kb_pa_saved_hartid
__kb_pa_saved_dtb
__kb_pa_boot_info
__kb_pa_page_table_root
__kb_pa_global_pointer
```

断言：

- `_skernel == KB_LOAD_BASE + KB_VMA_OFFSET`；
- raw 镜像入口在 `KB_LOAD_BASE`；
- `KB_LOAD_BASE` 对齐；
- 镜像/BSS 落在 `KB_PHYS_MAP_BASE..KB_PHYS_MAP_END`；
- `KB_VMA_OFFSET` 2 MiB 对齐，high 模式是 Sv39 高半区合法地址；
- 高 VMA 直接映射不越过 Sv39 的 39-bit 地址空间；
- `__bss_start/__bss_end` 8 字节对齐；
- 如果使用 GP，`__global_pointer$` 已定义，且高/低物理别名有效。

## 8. 入口与运行期约定

### 8.1 BSP 入口

入口 `_start` 位于 `.text.boot` 开头，执行：

1. `fence.i`，保证刚加载的指令可见（对 U-Boot `go` 和部分仿真器都安全）；
2. 保存 `a0`（boot hartid）和 `a1`（DTB PA）到 `.data.boot` 物理别名；
3. `csrw sie, zero`、`csrw sip, zero`，屏蔽中断；
4. 设置物理启动栈；
5. 清零 BSS（物理范围）；
6. 调用 C 侧 `kb_riscv64_cpu_setup` / `kb_riscv64_mmu_init_primary`；
7. 设置 `satp`、`sfence.vma`，跳到高 VMA continuation；
8. 设置高地址栈、GP、`stvec`；
9. 调用 `kb_riscv64_bootstrap()`。

启动汇编中的 C 调用应通过 PC 相对跳转；绝对物理地址通过 literal pool 或
`__kb_pa_*` 别名访问。高地址 continuation 的地址必须是绝对的链接 VMA 地址，
不能误用 PC 相对得到的物理地址。

### 8.2 AP 入口

- SBI HSM `hart_start(hartid, start_addr, opaque)` 中：
  - `start_addr` = AP 入口的物理地址；
  - `opaque` = mailbox 的物理地址；
- AP 入口收到 `a0 = hartid`，`a1 = mailbox PA`；
- AP 从 mailbox 读取逻辑 CPU 编号，选择自己的早期栈；
- 复用 BSP 已建立的 `satp` root 表，写 `satp` 和 `sfence.vma`；
- 切到高 VMA，设置高地址栈、GP、`stvec`，调用
  `kb_riscv64_ap_main(cpu_id, entry, arg)`；
- AP 不重新构建页表，也不清 BSS。

mailbox 布局建议与 AArch64 相同：

```text
offset 0  stack_top
offset 8  cpu_id
offset 16 entry
offset 24 arg
```

### 8.3 GP / small data

RISC-V GCC 默认可能使用 GP 相对寻址访问小数据。第一版建议：

- 在 linker fragment 中要求或补充 `__global_pointer$`；
- 入口在 MMU 前把 `gp` 设为 `__global_pointer$` 的物理别名，MMU 后切到高
  VMA 的 `__global_pointer$`；
- 如果目标完全使用 `-msmall-data-limit=0` 且不使用 GP，可明确记录该配置；
- `kb` 实现本身应避免 FP/SIMD；建议架构 CFLAGS 带 `-mgeneral-regs-only`
  （若工具链支持）或至少不依赖 F/D 寄存器。

## 9. Boot info 与公共 ABI

### 9.1 新增 boot protocol

在 `enum kb_boot_protocol` 尾部追加：

```c
KB_BOOT_PROTOCOL_SBI = 3
```

语义：RISC-V S-mode 由 SBI 固件（OpenSBI 等）通过 `a0/a1` 交接。

现有值不重排：

```text
0 unknown
1 Multiboot1
2 ARM64 Image
3 SBI
```

### 9.2 arch_state

新增 `include/kb/riscv64.h`：

```c
struct kb_riscv64_boot_state {
    uint64_t boot_hartid;
    uint32_t sbi_spec_version;
    uint32_t sbi_hsm_available;
    uint32_t sbi_srst_available;

    uint64_t load_base;
    uint64_t vma_offset;
    uint64_t page_table_root_pa;
    uint64_t trap_base;
    uint64_t boot_stack_top;
    uint64_t fdt_pa;
};
```

`boot_info->arch_state` 指向该结构。

### 9.3 boot_info 字段

```text
arch              = KB_ARCH_RISCV64
boot_protocol     = KB_BOOT_PROTOCOL_SBI
virt_mode         = KB_VIRT_NONE
platform_name     = platform profile 的 name（"qemu-virt"）
bootloader_name   = platform profile（可为 NULL 或 "opensbi"）
cmdline           = platform profile（默认 NULL）
memory_regions    = platform profile 静态数组（含 OpenSBI 保留区）
cpus              = platform profile 的 hartid 列表
boot_cpu_id       = 与入口 a0 匹配的逻辑 CPU 编号
fdt               = a1 的 VMA 别名
fdt_size          = 0（kb 不解析 DTB）
firmware_data     = 同 fdt
firmware_data_size= 0
features          = MMU | (cpu_count > 1 ? SMP) | (a1 != 0 ? FDT)
```

`boot_cpu_id` 不能通过 S-mode 的 `mhartid` 推导，必须保存入口 `a0` 后与
platform profile 的 hartid 列表比较；找不到时明确报错并停机。

## 10. 调试、关机与复位

- 调试 UART：QEMU virt NS16550A，`console_kind=8250`，基址 `0x10000000`，
  `reg_shift=0`；
- MMU 后通过低地址恒等映射访问 UART；如果未来平台不保留低地址映射，必须把
  UART 窗口放进 platform `device_regions`；
- 不依赖 OpenSBI console 扩展；后续可增加 `KB_PLATFORM_CONSOLE_SBI` 作为
  无直接 UART 平台的 fallback；
- `kb_system_poweroff()`：SBI SRST `SHUTDOWN`；
- `kb_system_reset()`：SBI SRST `COLD_REBOOT`；
- 扩展不可用或调用失败时，进入 `wfi` 循环。

## 11. 异常与停机

建议新增最小 `trap.S`：

- `stvec` 直接模式，入口地址 4 字节对齐；
- 保存通用寄存器、`sepc`、`scause`、`stval`，调用 C 侧 fatal 处理；
- MMU 前 `stvec` 指向物理别名，MMU 后指向高 VMA 地址；
- 只用于 kb 阶段，payload 接管后应安装自己的 trap 处理；
- 不实现中断路由/时钟/IPI，遇到异常直接打印并 `wfi`。

## 12. 公共 API 与配置影响

公共函数不变：

```c
kb_payload_entry
kb_cpu_start
kb_system_poweroff
kb_system_reset
kb_debug_putc / puts / hex64
```

新增/扩展：

- `include/kb/riscv64.h`；
- `KB_BOOT_PROTOCOL_SBI`；
- `KB_PLATFORM_QEMU_VIRT_RISCV64`；
- `KB_PLATFORM_POWER_SBI`；
- 按架构选择的默认 `KB_CONFIG_PLATFORM_RAM_BASE`；
- 可选 `KB_CONFIG_RISCV64_MAX_CPUS`（默认 `KB_CONFIG_CPU_COUNT`）；
- `kpackage.toml` 的 support 增加 `riscv64`、`qemu-virt`、`sbi`；
- kpm artifact 增加 `linker/kb_boot_riscv64.ld`；
- 单头生成器增加 `__riscv && __riscv_xlen == 64` 的架构组。

## 13. 测试计划

`tests/riscv64-smoke` 使用生成的单头和 `linker/kb_boot_riscv64.ld`，构建
raw binary payload，并通过以下 QEMU 命令运行：

```sh
qemu-system-riscv64 \
  -machine virt -cpu rv64 -smp 2 -m 256M \
  -bios default -display none -monitor none -no-reboot \
  -serial stdio -kernel build/kernel.bin
```

当前 `make smoke-riscv64` 覆盖：

1. low VMA、SMP：SBI HSM `hart_start` 启动 CPU1，SBI SRST 关机；
2. high VMA（`KB_VMA_OFFSET=0xffffffc000000000`）、SMP；
3. 非 1 GiB 对齐的 high VMA offset（验证多 L1 表/多窗口映射）。

实现过程中已确认 QEMU 对 raw binary 的 `-kernel` 加载路径可用，OpenSBI 将
入口固定在物理 `KB_LOAD_BASE`（`0x80200000`），不需要 ELF entry。

后续可补充的测试：`KB_CONFIG_PLATFORM_RAM_SIZE` 非默认值、
`KB_CONFIG_DEBUG=1/0` 切换、以及不同 `-smp` 数量的组合。

## 14. 分阶段实现

### 阶段 1：QEMU virt 最小启动

- `platform/qemu-virt-riscv64/platform.c`
- `linker/kb_boot_riscv64.ld`
- `arch/riscv64/entry.S`、`mmu.c`、`boot.c`、`debug.c`、`power.c`
- Sv39 low/high 映射
- NS16550 调试输出
- SBI SRST 关机/复位
- boot info / arch_state

### 阶段 2：SMP

- SBI HSM `hart_start`
- AP mailbox / AP 入口
- AP 复用 satp root 表
- boot hartid / 逻辑 CPU 映射
- high VMA AP 栈切换

### 阶段 3：打包与测试

- 单头生成器加入 riscv64 架构组
- kpackage support + linker artifact
- `tests/riscv64-smoke` QEMU 回归
- 文档更新

## 15. 待确认/风险

1. **QEMU RISC-V `-kernel` 入口**：已实测 raw binary 方式可用；ELF entry 与
   high VMA 的兼容性不作为第一版路径。
2. **SBI HSM AP 状态**：OpenSBI 从 M-mode 拉起 AP 时 `satp`/中断/栈的初始状态
   需实测确认；按 SBI 规范预期为 MMU off、S-mode。
3. **GP/small data**：当前实现/测试使用 `-mno-relax -msmall-data-limit=0`，
   同时入口仍设置 `gp = __global_pointer$`（linker 提供默认值），以便 payload
   使用小数据模型时也能工作。
4. **hartid 不连续**：QEMU 下连续 `0..N-1`；真实平台可能需要扩展 platform
   CPU/hartid 列表。
5. **高 VMA offset**：第一版默认 `0xffffffc000000000`（Sv39 高半区起点），是否
   需要支持其他 Sv39 offset 由平台/target 选择。
6. **Sv48/Sv57**：不在第一版范围；后续如果需要页表构建要按 mode 参数化。
7. **SBI console**：第一版直接访问 UART；没有直接 UART 的后续平台再增加 SBI
   console fallback。
8. **OpenSBI 保留内存**：boot info 的 `memory_regions` 必须区分 usable 与
   reserved，不能把 `0x80000000..0x80200000` 交给 payload 分配。

## 16. 参考

- RISC-V SBI Specification（BASE/HSM/SRST 扩展）
- OpenSBI 文档：SBI 入口寄存器与 hart 启动约定
- QEMU `virt` RISC-V 地址布局与 OpenSBI 默认固件
- `avatar-next` 的 RISC-V 启动、SBI 封装和 S-mode 页表实现，可作为实现参考；
- 本仓库 `docs/aarch64.md` 的 platform-first、静态 profile、linker 断言和 AP
  mailbox 设计。
