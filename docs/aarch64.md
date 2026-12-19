# kb AArch64 / QEMU virt 调研与实现方案

状态：**已实现**（QEMU virt；EL1、EL2->EL1 PSCI proxy、EL2+VHE；low/high VMA；静态 platform profile；PSCI SMP）。本文记录 AArch64 后端的目标、QEMU 实测结论、设计和实现说明；已实现部分以 `platform/`、`arch/aarch64/`、`include/kb/aarch64.h`、`linker/kb_boot_aarch64.ld` 和 `tests/aarch64-smoke/` 为准。

> **实现说明（平台优先 / 暂不运行时解析 DTS）**：项目初期决定 kb 运行时不解析 DTS。平台资源（内存窗口、CPU 列表、UART、PSCI/GIC 策略）由 `platform/<name>/platform.c` 静态填写；开发者或工具阅读 DTS 后把值写入对应的 platform profile。firmware 传入的 DTB 只作为原始指针透传到 boot info，`fdt_size` 为 0。本文第 5 节中按 FDT 自动生成 memory/cpu/psci 的设计保留为后续可选方向，当前实现以 `platform/qemu-virt-aarch64/platform.c` 为准。

## 1. 目标与边界

### 1.1 必须满足

- 先支持 **QEMU `virt`**；
- 支持从 **EL1 启动**；
- 支持从 **EL2 启动**；
- **VHE 是编译期可选项**，不是强制要求；
- 支持 **高地址 / 低地址两种链接模型**，语义参考 x86_64 的
  `KB_LOAD_BASE` / `KB_VMA_OFFSET`；
- 继续使用现有公共 ABI：`struct kb_boot_info`、
  `kb_payload_entry()`、`kb_cpu_start()`、`kb_system_poweroff()`、
  `kb_system_reset()`、`kb_debug_*()`；
- 不依赖 `kt`、`km`、`ks`，仍然只依赖 `ktypes`。

### 1.2 第一版不做

- EL3 启动；
- 真实开发板；
- 52-bit VA、16K/64K granule；
- KASLR / 运行期重定位；
- 完整 DTS/ACPI 解析；
- 完整 GIC/定时器驱动（由 payload 负责）；
- stage-2 / KVM / nested virtualization；
- RISC-V 64。

### 1.3 现有可复用代码

- `task_lab_demo/kt-demo-aarch64`：已有 EL1 QEMU virt、GICv3、PL011、
  PSCI HVC、MMU 的最小实现；
- `avatar-next/boot/aarch64`：已有 EL2/VHE、AArch64 高半区、PSCI 的实际实现；
- `mem-lab` / `km`：已有 AArch64 4K 页表格式定义，可作为 payload 页表实现的
  参考，但 `kb` 自身应保持独立，不依赖 `km`；
- `kb` 现有 x86_64 的地址模型、boot info、AP 启动和 single-header 生成方式。

## 2. QEMU 实测结论

测试环境：QEMU 8.2.2、aarch64-linux-gnu-gcc 13.3.0。

### 2.1 启动 EL 与 QEMU 参数

| QEMU 参数 | 起始 EL | 说明 |
|---|---:|---|
| `-machine virt` | EL1 | 默认 |
| `-machine virt,virtualization=on` | EL2 | 暴露 EL2 |
| `-machine virt,secure=on` | EL3 | 第一版不支持 |

`CurrentEL` 读取值的 bits [3:2]：`1` = EL1，`2` = EL2，`3` = EL3。
实测原始值分别是 `0x4` / `0x8` / `0xc`。

### 2.2 VHE 支持检测

VHE 由 `ID_AA64MMFR1_EL1.VH` 指示，字段位于 **bits [11:8]**，值为 `1` 表示支持。

| CPU | VH |
|---|---:|
| `cortex-a53` | 0，不支持 VHE |
| `max` / `cortex-a76` | 1，支持 VHE |

参考：[ARM ID_AA64MMFR1_EL1](https://developer.arm.com/documentation/100616/0400/register-descriptions/aarch64-system-registers/id-aa64mmfr1-el1--aarch64-memory-model-feature-register-1--el1)。

### 2.3 QEMU `-kernel`：raw Image 与 ELF 的关键区别

实测：

- `-kernel hello.elf`：**x0 = 0**，没有 DTB；
- `-kernel hello.bin`，带 ARM64 Image header：**x0 = DTB 物理地址**，
  `-m 256M` 时为 `0x48000000`。

因此第一版 QEMU 主路径应使用：

```text
QEMU -kernel <raw ARM64 Image>
x0 = DTB physical address
```

不要以 ELF `-kernel` 作为主路径，否则拿不到 DTB，无法从 `/memory`、`/cpus`、
`/psci` 获取平台信息。

ARM64 Image header 关键字段：

```text
code0
code1
text_offset  (offset 8)
image_size   (offset 16)
flags        (offset 24)
...
magic = "ARMd" (offset 56)
```

QEMU virt 实测使用：

```text
.text_offset = 0x80000
physical load address = 0x40080000
```

QEMU 会加载 raw Image 并把 DTB 地址放入 x0。header 处理可参考
[QEMU hw/arm/boot.c](https://qemu.googlesource.com/qemu/+/e60b38f445d0ca0c305440b07a23e8f0da73373a/hw/arm/boot.c#3)。

### 2.4 PSCI conduit

QEMU virt 的 DTB `/psci/method` 实测：

```text
默认 EL1 启动：             hvc
-machine virt,virtualization=on：smc
```

因此 `kb` 不能硬编码 HVC/SMC，应按以下顺序决定：

1. 解析 DTB `/psci/method`；
2. 如果没有 DTB：
   - EL2 进入：默认 SMC；
   - EL1 进入：默认 HVC；
3. 允许 target config 显式覆盖。

### 2.5 EL2 → EL1 模式的 PSCI 问题

如果从 EL2 进入，但 VHE 关闭，需要下降到 EL1。此时 QEMU 的 DTB 仍然声明
`psci/method = "smc"`，内核在 EL1 发出的 SMC 不能直接可靠地到达 PSCI。

实测：

- `HCR_EL2.TSC=1` 时，EL1 的 SMC 会 trap 到 EL2；
- 如果没有 EL2 处理，PSCI 不能正确完成；
- 不能把这条路径当成“EL1 直接 SMC 就行”。

完整支持 EL2→EL1 时，需要一个小型 **EL2 PSCI proxy**：

```text
EL1 SMC
  → trap 到 EL2
  → 检查 ESR_EL2.EC == SMC
  → EL2 执行 SMC 转发给 QEMU PSCI
  → 把结果写回 x0
  → ELR_EL2 += 4
  → eret 回 EL1
```

需要：

```text
HCR_EL2.TSC = 1
HCR_EL2.RW  = 1
VBAR_EL2   指向 kb EL2 向量表
```

风险：PSCI proxy 需要在每个 CPU 上有 EL2 栈，AP 入口也要重复相同的 EL2 初始化和
必要时下降逻辑。实现前应写一个最小 probe 验证 AP 的起始 EL。

## 3. 总体设计

### 3.1 启动模式决策

启动时读取 `CurrentEL`：

```text
EL1:
    直接按 EL1 kernel 运行。
    PSCI 使用 DTB 的 method，QEMU 默认是 HVC。
    virt_mode = KB_VIRT_NONE。

EL2 + VHE 允许 + 硬件 VH=1:
    设置 HCR_EL2.E2H/TGE。
    保持 EL2，但使用 EL1 寄存器别名运行。
    记录 boot_el=2, current_el=2。
    virt_mode = KB_VIRT_VHE。
    features |= KB_FEATURE_VHE。

EL2 + VHE 不允许/不可用:
    安装 EL2 向量表和 PSCI proxy。
    配置 EL1 状态，eret 下降到 EL1。
    记录 boot_el=2, current_el=1。
    virt_mode = KB_VIRT_NONE。

EL3:
    第一版明确 panic/调试输出，不静默挂死。
```

### 3.2 编译期配置建议

新增/约定：

```c
KB_CONFIG_AARCH64_VHE              /* 0: 不使用 VHE；1: EL2 且 VH=1 时启用 */
KB_CONFIG_AARCH64_EL2_PSCI_PROXY   /* EL2→EL1 时是否安装 proxy；默认 1 */
KB_CONFIG_AARCH64_DEBUG_UART_BASE  /* 默认 0x09000000 */
KB_CONFIG_AARCH64_MAX_CPUS         /* 或复用 KB_CONFIG_CPU_COUNT */
```

建议默认：

```c
KB_CONFIG_AARCH64_VHE = 0
KB_CONFIG_AARCH64_EL2_PSCI_PROXY = 1
```

VHE 默认关闭，避免现有按 EL1 编写的 payload 在 EL2 上意外改变行为。
开启 VHE 后，如果硬件不支持或从 EL1 启动，回退到 EL1 路径。

### 3.3 PSCI 支持

解析 DTB `/psci/method` 和 `/psci/cpu_on`。至少实现：

```text
PSCI_VERSION
PSCI_CPU_ON
PSCI_SYSTEM_OFF
PSCI_SYSTEM_RESET
```

后续可加 `PSCI_AFFINITY_INFO` 用于 online 查询。

PSCI 调用方式：

```text
EL1：HVC（QEMU 默认）
EL2 / VHE：SMC（QEMU virtualization=on）
EL2→EL1：EL1 发 SMC，由 EL2 proxy 转发
```

`kb_system_poweroff()` / `kb_system_reset()` 使用 PSCI `SYSTEM_OFF` /
`SYSTEM_RESET`。没有 PSCI 时退化为 `wfe` 循环。

### 3.4 GICv3 / 异常访问

`kb` 不拥有 GIC，但如果在 EL2 启动或从 EL2 下降，需要给 payload 留下正确环境：

- 若目标使用 GICv3，需要至少保证 `ICC_SRE_EL2.Enable = 1`，否则 payload
  在 EL1 访问 GICv3 系统寄存器可能失败；
- 可通过配置项 `KB_CONFIG_AARCH64_GICV3` 控制；
- 定时器访问需要配置：

```text
CNTHCTL_EL2 = EL1PCEN | EL1PCTEN | EL0PCTEN
CNTVOFF_EL2 = 0
```

- `kb` 自身建议用 `-mgeneral-regs-only` 编译，不在最早期启动阶段使用 FP/SIMD；
- 如果运行在 EL2，建议清 `CPTR_EL2.TFP`，让后续 payload 可以自行启用
  `CPACR_EL1.FPEN`；不要在 kb 阶段默认打开用户态 FP/SIMD。

## 4. 地址空间与 MMU

### 4.1 地址模型

沿用 x86_64：

```text
KB_LOAD_BASE  = 物理加载基址
KB_VMA_OFFSET = VA - PA
VA_BASE       = KB_LOAD_BASE + KB_VMA_OFFSET
```

QEMU virt 建议：

```text
KB_LOAD_BASE  = 0x40080000

低地址：
KB_VMA_OFFSET = 0x0000000000000000

高地址：
KB_VMA_OFFSET = 0xffff000000000000
VA_BASE       = 0xffff000040080000
```

要求：

- `KB_VMA_OFFSET` 为 2 MiB 对齐；
- 高地址模式只支持固定的 TTBR1 高半区偏移，不做 KASLR/重定位；
- `KB_LOAD_BASE`、`KB_VMA_OFFSET` 通过 payload target 的 linker `--defsym`
  和编译期宏提供；
- 高地址模式下，C 代码、`kb_boot_info`、FDT、cmdline、bootloader name、
  `memory_regions`/`cpus` 数组、`arch_state` 使用 VMA；
- `memory_regions` 的 base/size 仍是物理地址/长度。

### 4.2 初始映射

第一版采用：

```text
4KB granule
48-bit VA
4KB page

TTBR0：低地址恒等映射
TTBR1：高地址直接映射
```

初页表覆盖：

```text
0x00000000 .. 0x40000000   Device-nGnRnE   /* GIC / PL011 / platform */
0x40000000 .. 0x80000000   Normal WB       /* RAM / Image / DTB */
```

高地址模式再把同样物理范围映射到：

```text
0xffff000000000000 .. 0xffff000040000000   Device
0xffff000040000000 .. 0xffff000080000000   Normal
```

建议的 MAIR/TCR 基础值：

```text
MAIR Attr0 = Normal WB RA/WA
MAIR Attr1 = Device-nGnRnE

TCR_EL1.T0SZ = 16          /* 48-bit low VA */
TCR_EL1.T1SZ = 16          /* 48-bit high VA */
TG0 = 0                    /* 4KB */
TG1 = 2                    /* 4KB */
SH0/SH1 = Inner Shareable
IRGN0/ORGN0/IRGN1/ORGN1 = WB RA/WA
```

页表可使用 L1 1 GiB block descriptor；第一版不必做完整 4KB 页映射。
高地址模式下，启动代码在分页前只使用 linker fragment 提供的物理别名。

### 4.3 分页切换流程

```text
物理地址运行
  → 清 BSS / 建立初页表
  → 设置 TTBR0/TTBR1、MAIR、TCR
  → 设置 SCTLR_EL1.M
  → ISB
  → 跳到高 VMA 的 continuation
  → 设置高地址栈
  → 安装异常向量（VBAR_EL1 / VHE alias）
  → 调用 C 侧 bootstrap
```

低地址模式不跳高地址，直接继续在物理地址运行。

### 4.4 编译器选项

AArch64 高半区建议：

```text
-fno-pic
-fno-pie
-mno-outline-atomics
```

默认 small code model 可以工作；`avatar-next` 的 AArch64 高半区没有使用
`-mcmodel=large`。如果后续遇到 relocation 问题，再单独评估。

`kb` 自身建议：

```text
-mgeneral-regs-only
```

payload 的 FP/SIMD 由 payload 自己配置。

### 4.5 Linker fragment

新增：

```text
linker/kb_boot_aarch64.ld
```

需要提供：

```text
__kb_pa_entry
__kb_pa_bss_start
__kb_pa_bss_end
__kb_pa_boot_stack_top
__kb_pa_ttbr0_root
__kb_pa_ttbr1_root
__kb_pa_boot_info
__kb_pa_saved_dtb
```

以及：

- AArch64 Image header 位于物理镜像开头；
- Image header 的 `text_offset` 默认按 `KB_LOAD_BASE & 0x1FFFFF` 推导（`KB_IMAGE_TEXT_OFFSET` 可覆盖）；
- `image_size` 从链接符号计算；
- code0 是到启动入口的相对分支；
- 断言 `KB_LOAD_BASE`、`KB_VMA_OFFSET`、镜像/BSS、初始物理映射范围（`KB_PHYS_MAP_BASE/END`）合法；
- 高地址模式下所有启动前代码通过 `__kb_pa_*` 访问数据。

## 5. FDT 与 boot info

### 5.1 最小 FDT 解析

第一版只解析必要字段，不实现完整 DTS parser：

- `/memory` 的 `reg`：生成 `memory_regions`；
- `/cpus` 下的 CPU 节点 `reg`：CPU 数量、MPIDR；
- `/chosen` 的 `bootargs`：生成 `cmdline`；
- `/psci` 的 `method`：HVC/SMC；
- `/model` 或 `/compatible`：平台名/兼容性判断。

FDT 是 big-endian，需要独立的 `be32/be64` 读取函数。解析前校验：

```text
magic == 0xd00dfeed
totalsize
structure block
strings block
```

FDT 指针来自 QEMU x0（物理地址），在高地址模式下转换为高地址 VMA 后再解析或传递。DTB 原始指针同时填入：

```text
fdt
fdt_size
firmware_data
firmware_data_size
features |= KB_FEATURE_FDT
```

建议 `platform_name = "qemu-virt"`；`bootloader_name` 可先为 NULL 或根据
FDT `/chosen` 信息填写。不要在 FDT 解析前假设 CPU 数量或内存大小。

### 5.2 新增 boot protocol

建议在 `enum kb_boot_protocol` 增加：

```c
KB_BOOT_PROTOCOL_ARM64_IMAGE
```

`KB_ARCH_AARCH64`、`KB_VIRT_VHE`、`KB_FEATURE_FDT` 已有。

### 5.3 AArch64 arch_state

建议新增：

```c
struct kb_aarch64_boot_state {
    uint32_t boot_el;       /* 初始 EL：1 或 2 */
    uint32_t current_el;    /* 建立环境后的 EL */
    uint32_t psci_method;   /* HVC / SMC */
    uint32_t vhe_enabled;
    uint32_t psci_proxy;    /* 是否存在 EL2 PSCI proxy */

    uint64_t load_base;
    uint64_t vma_offset;

    uint64_t ttbr0_pa;
    uint64_t ttbr1_pa;
    uint64_t vector_base;
    uint64_t boot_stack_top;

    uint64_t fdt_pa;
};
```

`arch_state` 指向该结构。字段语义：

- `boot_el=2, current_el=1`：从 EL2 进入，已下降到 EL1；
- `boot_el=2, current_el=2, vhe_enabled=1`：VHE 模式；
- `boot_el=1, current_el=1`：EL1 启动；
- `psci_proxy=1`：EL2→EL1 模式存在 SMC proxy。

boot info 的 `boot_cpu_id` 应与 FDT 中当前 MPIDR 对应；当前 QEMU 下通常为 0。
`cpu_count` 和 `cpus` 从 FDT 生成，若超过编译期容量则报错或截断，不能越界。

## 6. EL2 / EL1 寄存器初始化

### 6.1 EL2 + VHE

```text
HCR_EL2.E2H = 1
HCR_EL2.TGE = 1
HCR_EL2.RW  = 1

CPTR_EL2.TFP = 0
CNTHCTL_EL2 = EL1PCEN | EL1PCTEN | EL0PCTEN
CNTVOFF_EL2 = 0
```

如果 GICv3：

```text
ICC_SRE_EL2.Enable = 1
```

VHE 下使用 EL1 寄存器名配置 MMU、向量和 TLS；`E2H=1` 时它们对应 EL2 寄存器。

### 6.2 EL2 + 不使用 VHE（下降到 EL1）

```text
HCR_EL2.RW  = 1
HCR_EL2.TSC = 1          /* SMC trap 到 EL2，供 PSCI proxy */
HCR_EL2.TGE = 0
CPTR_EL2.TFP = 0
CNTHCTL_EL2 / CNTVOFF_EL2 配置同 EL2
```

然后：

```text
SPSR_EL2 = EL1h + masked DAIF
ELR_EL2  = EL1 entry physical alias
eret
```

同时安装 EL2 向量表和 PSCI proxy。EL2 栈必须有效，因为 SMC trap 会使用它。

### 6.3 EL1 启动

直接使用 EL1 寄存器配置 MMU、向量和 PSCI。QEMU 默认 PSCI conduit 为 HVC。

## 7. AP / SMP

继续使用：

```c
enum kb_status kb_cpu_start(uint32_t cpu_id, uintptr_t stack_top,
                            kb_cpu_entry_fn entry, void *arg);
```

AArch64 后端：

1. 从 FDT 解析 CPU 列表和 MPIDR；
2. 根据 `/psci/method` 选择 HVC/SMC；
3. 调用 PSCI `CPU_ON`，target_cpu 为目标 MPIDR；
4. context_id 可传 CPU 逻辑编号，或传 AP mailbox 物理地址；
5. AP 入口必须能处理自己的 CurrentEL：
   - EL1：建立 EL1 环境；
   - EL2 + VHE：建立 VHE；
   - EL2 + VHE 关闭：建立 EL2 proxy 并下降到 EL1；
6. AP 入口完成页表和 MMU 初始化后跳到高地址，并调用 `entry(cpu_id, arg)`；
7. 第一版可以要求 BSP 等前一个 AP online 后再启动下一个，与 x86 行为一致。

需要先验证 QEMU 在不同模式下 `CPU_ON` 启动 AP 时的 EL，尤其是：

- EL2→EL1 + PSCI proxy 模式；
- VHE 模式；
- 多核 AP 是否继承 BSP 的 EL。

## 8. 早期调试与复位

- 串口：QEMU virt PL011，物理基址 `0x09000000`；
- 通过 `KB_CONFIG_DEBUG` 控制；
- 早期输出建议包含：
  - `CurrentEL`
  - VHE hardware/active
  - DTB 地址
  - `KB_LOAD_BASE` / `KB_VMA_OFFSET`
  - MMU 切换点
  - FDT 解析结果
- 关机/复位：PSCI `SYSTEM_OFF` / `SYSTEM_RESET`；EL2→EL1 模式下走 proxy；
- 无 PSCI 时退化为 `wfe` 循环。

## 9. 代码结构建议

```text
arch/aarch64/
├── entry.S            EL1/EL2/VHE 入口、Image header、MMU 切换
├── vectors.S          异常向量表、EL2 SMC proxy
├── boot.c             boot info 构造、handoff
├── fdt.c              最小 FDT 解析
├── mmu.c              初页表/地址空间
├── psci.c             CPU_ON / SYSTEM_OFF / SYSTEM_RESET
├── ap.c               AP 启动和 PSCI mailbox
├── debug.c            PL011
├── power.c            PSCI poweroff/reset
└── internal.h
include/kb/
├── aarch64.h          AArch64 初始资源/arch_state
└── ...
linker/
├── kb_boot.ld         x86_64（保留）
└── kb_boot_aarch64.ld AArch64
```

需要改造：

- `Makefile`：支持 `ARCH=aarch64` 的源文件、CFLAGS、single-header 检查；
- `tools/amalgamate.py`：支持 AArch64 汇编/C 源和架构宏；
- `kpackage.toml`：为 `kb` 增加 AArch64、`qemu-virt`、`arm64-image` 支持；
- 单头封装：当前 `kb.h` 是 x86_64 专用，需要决定：
  - 做一个双架构 `kb.h`，由编译器宏选择实现；或
  - 发布 `kb_x86_64.h` / `kb_aarch64.h` 两个 artifact；
- 现有 x86_64 的 `kb_boot.ld` 不能直接用于 AArch64；AArch64 需要独立 linker fragment。

## 10. 分阶段实现计划

### 阶段 1：QEMU AArch64 最小启动

- raw ARM64 Image header；
- EL1 / EL2 检测；
- EL2→EL1 下降；
- VHE 编译开关和检测；
- PL011 调试；
- PSCI poweroff/reset；
- 初页表 low/high VMA；
- 最小 FDT `/memory`、`/cpus`、`/psci`；
- boot info 构造；
- EL3 明确失败。

### 阶段 2：SMP / AP

- PSCI `CPU_ON`；
- MPIDR 映射；
- AP 入口的 EL2/EL1/VHE 处理；
- 高地址 AP 启动；
- EL2 SMC proxy 和 AP 模式验证。

### 阶段 3：打包与集成

- `kpackage.toml` 增加 AArch64 support；
- 单头生成支持 AArch64；
- 生成 AArch64 linker fragment；
- 在 `kt-demo-aarch64` 或新的 QEMU target 中做端到端验证；
- 再决定双架构单头还是分架构 artifact。

## 11. QEMU 测试矩阵

```text
EL1 / no VHE:
  qemu-system-aarch64 \
    -machine virt -cpu cortex-a53 -smp 1 -m 256M \
    -display none -monitor none -no-reboot \
    -serial stdio -kernel build/kernel.bin

EL2 / no VHE:
  qemu-system-aarch64 \
    -machine virt,virtualization=on -cpu cortex-a53 -smp 1 -m 256M \
    -display none -monitor none -no-reboot \
    -serial stdio -kernel build/kernel.bin

EL2 / VHE:
  qemu-system-aarch64 \
    -machine virt,virtualization=on -cpu max -smp 1 -m 256M \
    -display none -monitor none -no-reboot \
    -serial stdio -kernel build/kernel.bin

EL1 / VHE hardware present but VHE option on:
  应回退到 EL1，virt_mode=KB_VIRT_NONE，不设置 KB_FEATURE_VHE。

EL3:
  -machine virt,secure=on
  第一版应输出明确错误，不静默挂死。
```

高地址和低地址都应分别用 raw Image 验证。

## 12. 待确认/风险

1. EL2→EL1 模式下 PSCI proxy 的具体实现和 AP 启动 EL；
2. VHE 默认开关是 0 还是 1；建议默认 0；
3. AP 的 context_id 用 CPU 编号还是 mailbox 物理地址；
4. 多架构单头封装方案；
5. GICv3 `ICC_SRE_EL2` 是否应由 kb 强制开启，还是由 payload/config 控制；
6. 是否需要在阶段 1 解析 `/reserved-memory` 或 initrd；
7. 高地址模式下 `KB_VMA_OFFSET` 是否只允许 `0xffff000000000000`，还是允许其他
   TTBR1 高半区地址；
8. AP 多核启动是否要求在 VHE 关闭的 EL2→EL1 模式下也支持。

## 13. 参考实现与资料

- `task_lab_demo/kt-demo-aarch64`：EL1 QEMU virt + GICv3 + PSCI HVC + MMU；
- `avatar-next/boot/aarch64`：EL2/VHE + AArch64 高半区启动；
- `avatar-next/include/arch/aarch64`：PSCI、TCR、MAIR、MMU、早期 VM 头；
- [ARM ID_AA64MMFR1_EL1](https://developer.arm.com/documentation/100616/0400/register-descriptions/aarch64-system-registers/id-aa64mmfr1-el1--aarch64-memory-model-feature-register-1--el1)
- [QEMU hw/arm/boot.c](https://qemu.googlesource.com/qemu/+/e60b38f445d0ca0c305440b07a23e8f0da73373a/hw/arm/boot.c#3)

## 14. 新上下文开工检查清单

在另一个上下文开始实现前，先确认：

- [x] AArch64 源码、架构头、linker fragment 与双架构单头打包已实现；
- [x] 已跑通 raw Image + DTB + EL1 的最小 probe；
- [x] 已跑通 EL2→EL1 + PSCI proxy 的最小 probe；
- [x] 已验证 EL2 + VHE 的 `HCR_EL2.E2H/TGE` 路径；
- [x] 已实现 MMU low/high VMA（含非 1 GiB 对齐的 2 MiB offset）；
- [x] 已接 platform profile、boot info、AP/PSCI 和 kpm packaging；可用 `make smoke-aarch64` 回归。

