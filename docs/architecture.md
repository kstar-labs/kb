# kb 架构

`kb` 是固件/U-Boot/OpenSBI/QEMU loader 之后、payload 内核之前的早期启动库。
它把不同平台的“最早期入口”和“boot/platform 信息”收敛成一个明确边界，让
payload 不必在每一个内核里重新实现 Multiboot/FDT 入口、早期串口、AP 启动
和复位路径。

本文描述当前已实现的 x86_64 原型以及尚未实现的 QEMU AArch64 / RISC-V 64
方案。当前只验证 x86_64；AArch64 和 RISC-V 的条目是设计目标，不是已有功能。

## 1. 范围

### 1.1 阶段边界

```text
  QEMU loader / firmware / U-Boot / OpenSBI
        │
        ▼   架构入口寄存器、初始上下文、可能的原始 firmware 数据
  kb 入口（arch 相关）
        │  最早期串口/CPU 环境、boot info 构造
        ▼
  kb_payload_entry(const struct kb_boot_info *)
        │
        ▼
  payload 内核：内存管理、调度、驱动、文件系统……
```

`kb` 的职责是：

- 提供 payload 可链接的架构入口和最小启动环境；
- 构造并传递统一、版本化的 boot info；
- 在早期环境可用时提供编译期可控的串口调试输出；
- 提供 CPU bring-up（“开机”）和系统复位/关机接口；
- 保留平台原始信息（memory map、firmware 数据、FDT 指针等），供 payload 继续使用。

`kb` **不是** bootloader，不负责：

- 从存储、网络或文件系统加载镜像；
- 实现 U-Boot、OpenSBI、ACPI 或设备驱动栈；
- 接管调度器、内存管理器、virtio/块设备、文件系统；
- 解析并实现完整的 DTS/ACPI 设备模型（原因见第 7 节）；
- 在真实开发板上替代固件。

ESP32 不在当前范围内。真实板卡（rk3588、sg2002、k3 等）也暂不验证；QEMU
x86_64 是第一个目标，QEMU AArch64 和 QEMU RISC-V 64 随后，均不修改
`avatar-next`。

### 1.2 平台矩阵

| 平台 | 入口/固件接口 | 当前状态 |
|---|---|---|
| QEMU q35 x86_64 | Multiboot1 | 已实现，在 kt-demo 中验证 1/4/8 CPU |
| QEMU virt AArch64 | QEMU/U-Boot handoff，x0 传 DTB；EL2/EL1 入口 | 计划 |
| QEMU virt RISC-V 64 | OpenSBI/U-Boot 后的 S-mode，a0=hartid，a1=DTB | 计划 |

VHE 只对 AArch64 有意义，并且是可选能力。x86_64 没有 VHE；当前 x86_64
boot info 中 `virt_mode` 固定为 `KB_VIRT_NONE`。

## 2. 代码结构与依赖

```text
kboot-lab/
├── include/kb/
│   ├── kb.h          # 通用 API、boot info、CPU info、feature/virt 枚举
│   ├── config.h      # KB_CONFIG_DEBUG、KB_CONFIG_CPU_COUNT 等编译期配置
│   ├── debug.h       # 早期调试输出接口
│   └── x86_64.h      # x86_64 初始 GDT/页表/引导栈等架构资源
├── arch/x86_64/
│   ├── entry.S       # Multiboot1 入口，32→64 位，BSS 清零，调用 C 侧 bootstrap
│   ├── boot.c        # Multiboot 校验、boot info 构造、payload handoff
│   ├── io.h          # 早期端口 I/O 公共 helper（C 模块间复用）
│   ├── internal.h    # x86_64 内部接口和 AP/mailbox 常量
│   ├── multiboot.h   # kb 消费的最小 Multiboot1 结构
│   ├── ap.c          # xAPIC INIT/SIPI、低地址 trampoline 准备、kb_cpu_start
│   ├── ap_trampoline.S
│   ├── debug.c       # QEMU COM1 早期调试
│   └── power.c       # QEMU reset/poweroff
├── tools/amalgamate.py  # 生成发布用单头
├── kpackage.toml     # kpm 包：generator + 唯一 artifact
├── docs/architecture.md
├── Makefile          # 模块编译检查 + single-header 生成/检查
└── README.md
```

唯一外部依赖是 `ktypes`。`kb` 不依赖 `kt`、`km` 或 `ks`；它只需要基础类型、
`NORETURN`、`offsetof`、`PACKED` 等宏。目标构建在 include 路径中提供
`ktypes.h`，并传入 `KB_CONFIG_*` 编译宏。

源码保持模块化架构；发布时 `tools/amalgamate.py` 把公共头、内部头、C 源和
两个汇编源合并为单个 `build/single-header/kb.h`。生成的单头里，x86_64 汇编
以文件作用域的 `__asm__` 形式嵌入，C 实现和声明以 `KB_IMPLEMENTATION` 为边界；
模块化源中的 include 不会泄漏到单头。kpm 包使用 `[generate]` 调用
`make single-header`，并只发布 `include/kb.h` 这一个 artifact。

`kt-demo` 通过 kpm 消费生成后的单头，并在 `ports/kb/kb_impl.c` 中定义
`KB_IMPLEMENTATION`。linker script 仍由 payload 持有：入口段位置、边界符号和
用户自定义输出段不在 kb 包内。

## 3. Boot info ABI v1

payload 通过 `kb_payload_entry()` 收到一个指向 `struct kb_boot_info` 的指针。
该对象位于 kb 的静态存储中，在 payload 运行期间保持有效。

```c
struct kb_boot_info {
    uint32_t magic;                 /* KB_BOOT_INFO_MAGIC = "KBOO" */
    uint16_t version;               /* KB_BOOT_INFO_VERSION = 1 */
    uint16_t size;

    uint64_t features;              /* KB_FEATURE_* */
    uint32_t arch;                  /* enum kb_arch */
    uint32_t boot_protocol;         /* enum kb_boot_protocol */
    uint32_t virt_mode;             /* enum kb_virt_mode */
    uint32_t boot_cpu_id;
    uint32_t cpu_count;
    uint32_t memory_region_count;

    const char *platform_name;
    const char *bootloader_name;
    const char *cmdline;

    const struct kb_memory_region *memory_regions;
    const struct kb_cpu_info *cpus;

    const void *fdt;
    uint64_t fdt_size;
    const void *acpi_rsdp;

    const void *firmware_data;
    uint64_t firmware_data_size;

    const void *arch_state;
};
```

### 3.1 字段语义

- `features`：平台能力，当前定义 `MMU`、`SMP`、`VHE`、`FDT`、`ACPI`。
  功能存在不等于已经启用；例如 AArch64 只有在确实从 EL2 进入并建立 VHE
  环境后才会同时设置 `KB_FEATURE_VHE` 和 `virt_mode = KB_VIRT_VHE`。
- `arch`、`boot_protocol`、`virt_mode`：让 payload 在不假设编译期目标的情况下
  判断入口来源。
- `boot_cpu_id`：启动 CPU 的逻辑编号；当前 x86_64 为 0。
- `cpu_count` / `cpus`：逻辑 CPU 信息和硬件 ID。`cpus[cpu_id]` 的
  `hardware_id` 在 x86_64 是 APIC ID，在 AArch64 规划中是 MPIDR，在 RISC-V
  则是 hartid。
- `memory_regions`：kb 将固件提供的 memory map 规范化为 64 位
  base/size + `KB_MEMORY_*` 类型。数组由 kb 复制，不是指向固件的原始数组。
  kb 不负责从 usable 区域中扣除 payload 镜像、boot info 所在页或模块内存；
  payload 必须自行保留这些区域。
- `fdt` / `fdt_size`：AArch64/RISC-V 的原始 FDT 指针；x86_64 当前为 NULL。
- `acpi_rsdp`：预留给 ACPI；x86_64 原型当前不扫描 ACPI，为 NULL。
- `firmware_data` / `firmware_data_size`：交给平台的原始 firmware 快照指针。
  x86_64 目前是 Multiboot info 本身的指针，payload 可以读取 kb 未消费的字段。
- `arch_state`：架构私有状态。x86_64 指向 `struct kb_x86_64_boot_state`，
  其中包含初始 GDT、PML4 和引导栈信息。

### 3.2 生命周期和所有权

- `kb_boot_info` 自身和 memory map 数组由 kb 保存，在 payload 的地址空间建立
  之后仍可访问（前提是 payload 没有覆盖 kb 所在的内核映像）。
- `platform_name` 是静态字符串；`cmdline`、`bootloader_name` 当前直接指向
  bootloader 提供的内存。它们只在 payload 重用那段物理内存之前有效。需要
  长期保存的 payload 必须先复制。
- `firmware_data` 同样是 raw view；`fdt`/`acpi_rsdp` 也按同样原则处理。
- `arch_state` 是借用指针，生命周期跟随对应的 kb 静态对象或初始架构资源。
- x86_64 初始 GDT、PML4 和 bootstrap stack 目前通过
  `kb_x86_64_boot_gdt` / `kb_x86_64_boot_pml4` /
  `kb_x86_64_boot_stack_*` 导出，payload 可以继续使用，直到安装自己的架构
  状态。它们是过渡性的共享资源，并不表示 kb 将永久拥有内核 GDT/页表。

### 3.3 版本策略

- `magic` 固定为 `0x4B424F4F`（ASCII `KBOO`）。
- `version` 在 ABI 不兼容变化时增加；`size` 用于 payload 识别结构长度。
- 新字段原则上在结构尾部追加，同时递增版本；payload 应先校验 magic/version
  再读取字段。当前 payload（kt-demo）做这两个校验。
- 枚举值不在旧值上重排。`KB_ARCH_*`、`KB_BOOT_PROTOCOL_*`、`KB_MEMORY_*`
  已经为 AArch64/RISC-V/FDT/ACPI 预留枚举项或 feature 位。

### 3.4 当前平台信息来源

v1 的 boot info 采用“loader 提供 + 编译期 profile”的混合来源：

| 信息 | x86_64 当前来源 |
|---|---|
| memory map | Multiboot1 mmap；缺失时回退到 `mem_lower`/`mem_upper` |
| bootloader name / cmdline | Multiboot1 flags + 指针 |
| CPU 数量 | `KB_CONFIG_CPU_COUNT`（kt-demo 从 target `SMP` 派生） |
| CPU 硬件 ID | 逻辑编号 `0..N-1`，即 QEMU xAPIC ID |
| platform_name | 编译期固定的 `"qemu-q35"` |
| firmware raw data | Multiboot info 指针 |
| ACPI / FDT | 当前均为 NULL |

ACPI MADT、FDT `/cpus` 等运行期发现机制尚未接入。对于 QEMU x86_64 的第一批
目标，这个静态 profile 足够；真正的运行期发现会放到下一阶段的 platform
provider。

## 4. x86_64 / QEMU q35 / Multiboot1

### 4.1 入口流程

```text
QEMU Multiboot1 loader
  │ EAX=0x2BADB002, EBX=multiboot info physical address
  ▼
entry.S: _start (32-bit, .text.boot)
  │ 保存 magic/info；加载最小 GDT 和 bootstrap stack
  │ 可选 K 心跳
  │ 打开 PAE；CR3=kb_x86_64_boot_pml4；打开 EFER.LME；CR0.PG
  ▼
boot64_entry (long mode)
  │ 装入 64-bit GDT；清零 BSS；可选 L 心跳
  ▼
kb_x86_64_bootstrap(magic, info_phys)
  │ 校验 Multiboot magic；解析 memory map/cmdline/loader name
  │ 构造 struct kb_boot_info
  │ 可选 C 侧早期调试摘要
  ▼
kb_payload_entry(&kb_boot_info)
```

`entry.S` 的 Multiboot header 在 `.text.boot` 开头，并提供 `_skernel`、
`_edata`、`_ebss` 等地址字段，因此链接器必须把 `.text.boot` 和 `.data.boot`
放在 QEMU 可加载的物理地址处。当前 kt-demo 链接在 0x200000 并使用恒等映射；
`kb` 的独立仓库目前只做编译检查，完整链接由消费方提供。

### 4.2 初始地址空间

- 2 MiB 大页把 0..1 GiB 建成恒等映射，默认 WB；
- PDPT[3] 中映射 FEC00000（IOAPIC）和 FEE00000（LAPIC）所在窗口，使用
  uncached 属性；
- 当前 QEMU 目标使用 256 MiB，因此 1 GiB 上限足够；超过 1 GiB 的 RAM 不在
  初始映射内；
- LAPIC 基址固定为 `0xFEE00000`，只支持 xAPIC MMIO，x2APIC 尚未实现。

payload 在进入自己的内存管理阶段后可以替换 PML4/页表；在此之前，kb 的
映射是内核启动的共用基础。x86_64 初始 GDT 共 8 项，包含内核/user 段和
一个 16 字节 TSS 描述符占用的两个槽位；TSS 的具体内容由 payload 填写。

### 4.3 Boot info 构造

`boot.c` 消费 Multiboot1 的最小字段：

- `MEM_MAP`：逐项读取 `size`，校验步长和长度，转换为
  `kb_memory_region`；类型 1..5 对应 usable/reserved/ACPI reclaim/ACPI NVS/
  bad，其他类型归一为 reserved；
- 若没有 memory map，但有 memory info，则用 `mem_lower`/`mem_upper` 构造
  usable/reserved 区域；
- `BOOT_LOADER_NAME` 和 `CMDLINE` 只在 flag 置位且指针非零时传入；
- 最多保存 `KB_CONFIG_MAX_MEMORY_REGIONS`（默认 32）个区域，超出时早期调试
  输出错误并停机，不静默截断；
- CPU 表来自 `KB_CONFIG_CPU_COUNT`，每项逻辑编号和 APIC ID 均为编译期索引；
- 当前 `features` 固定包含 MMU，CPU 数量大于 1 时再包含 SMP。

当前 kt-demo/QEMU 256M 的一次启动中，boot info 报告了 9 个 memory region、
4 个 CPU 和 `bootloader=qemu`。

### 4.4 早期调试开关（`KB_CONFIG_DEBUG`）

这是面向初级开发者的 bring-up 开关，编译期生效：

- `KB_CONFIG_DEBUG=1` 时，`entry.S` 在 32 位入口后输出原始字符 `K`，进入
  64 位长模式后输出 `L`；
- C 层在 UART 初始化后输出可读摘要，例如：
  `kb: platform=qemu-q35 cpu_count=... memory_regions=...`；
- 实现直接写 COM1（0x3F8），不依赖 kt-demo 的 serial/console、内存分配、
  中断或格式化库；因此它能用于“连 C 都还没跑到”的阶段定位；
- 每个字符只有有界等待，避免缺少串口时让启动挂死；
- `KB_CONFIG_DEBUG=0` 时，汇编心跳和 C 调试实现均不输出。C 调试 API
  （`kb_debug_putc/puts/hex64`）仍然链接，但为空操作；
- 开关由编译期宏控制，不做运行时切换。新增的 `KB_CONFIG_DEBUG` 是
  kt-demo target 的 `[config]` 项，直接构建时可通过
  `make KB_CONFIG_DEBUG=0` 关闭。

当前实现只有 0/1 两级。“先串口、后格式化输出”的分级、或把早期输出改成
结构化事件，是后续可以扩展的方向，但不在 v1 的承诺范围内。

### 4.5 多核启动

通用 API 是：

```c
enum kb_status kb_cpu_start(uint32_t cpu_id, uintptr_t stack_top,
                            kb_cpu_entry_fn entry, void *arg);
```

x86_64 内部流程：

1. `kb_cpu_start()` 通过 boot info 的 CPU 表把逻辑 `cpu_id` 映射为 APIC ID；
2. 首次调用时把 AP trampoline 复制到低地址 `0x7000`，并清除该页；
   trampoline 最大 0xF00 字节，保留 `0x7F00` 起的 mailbox/临时栈区域；
3. 把 AP 栈顶、逻辑 CPU 编号、C 入口和参数写入低地址 mailbox；
4. 通过本地 APIC 发送 INIT，等待 10 ms，再发送两次 SIPI；
5. AP 从实模式 SIPI 向量进入 trampoline，建立自己的临时 GDT、进入长模式、
   装入 kb 的初始 PML4/GDT，切换到 mailbox 中的栈，最终进入
   `kb_x86_64_ap_boot()` 并调用 `entry(cpu_id, arg)`；
6. 调用者仍需等待 AP 自己报告 online，然后才能继续。

当前实现的约束：

- 要求 BSP 已经初始化本地 APIC（APIC enable + SVR enable）；kb 不分配
  LAPIC 向量，也不接管中断控制器。x86_64 AP bring-up 与内核 LAPIC 初始化
  由宿主分工；
- 只支持 xAPIC、APIC ID 0..0xFF、QEMU 当前的连续 ID profile；
- 一次只启动一个 AP，前一个 AP online 后再启动下一个；mailbox 是单槽的；
- 延迟使用 PIT channel 2，以保证在没有 TSC 标定的早期也可以使用；
- 这些约束在 AArch64（PSCI）和 RISC-V（SBI HSM）上会由各自架构入口替代。

### 4.6 系统复位 / 关机

- `kb_system_reset()`：通过 8042 键盘控制器 pulse reset；
- `kb_system_poweroff()`：向 QEMU q35 的 ACPI S5/legacy 端口写入关机序列；
- 两者都在写端口后停机，不解析 ACPI DSDT，也不实现真实板卡的 PMIC/EC；
- 当前 QEMU 原型中手动验证了 reset 和 poweroff，QEMU 在
  `-no-reboot` 下会按预期退出；kt-demo 的自动化测试仍使用
  `isa-debug-exit` 来得到 PASS 状态，不把系统关机当作测试通过信号。

### 4.7 x86_64 已知限制

- 平台 profile 硬编码 `qemu-q35`，CPU 数量和 APIC ID 是静态的；
- 不支持 x2APIC、不解析 ACPI/MADT、不支持超过 1 GiB RAM 的初始映射；
- AP bring-up 依赖 BSP 的 APIC 已由内核初始化；
- 不提供完整的 GDT/TSS/页表所有权模型，初始资源仍通过架构头导出；
- 只验证 QEMU q35 + KVM/TCG，不验证真实 x86_64 板卡。

## 5. QEMU AArch64 设计目标

尚未实现；下面记录接口和平台边界，避免后续在 kt-demo 中重复探索。

- **入口**：QEMU virt / U-Boot 之后的 AArch64 入口，期望通过 `x0` 获得 DTB；
  入口可能位于 EL2 或 EL1。kb 需要根据实际 CurrentEL 建立最小环境；若在
  EL2，可按配置选择保持 EL2 或下降 EL1。
- **VHE**：可选、仅 AArch64。如果从 EL2 进入并启用 VHE，使用
  `HCR_EL2.E2H` 等寄存器和 EL2 侧虚拟化寄存器，boot info 中设置
  `KB_FEATURE_VHE` 和 `KB_VIRT_VHE`。没有 EL2 或未启用时保持
  `KB_VIRT_NONE`。VHE 是后续独立里程碑，不进入 x86_64 或第一版 AArch64
  交付。
- **CPU 启动**：通过 PSCI `CPU_ON` 启动非启动 CPU；具体调用方式（SMC/HVC）
  和 CPU ID 由 FDT 或平台 profile 提供。NON-SECURE 入口和每个 CPU 的栈由
  payload 回调管理。
- **关机/复位**：通过 PSCI `SYSTEM_OFF` / `SYSTEM_RESET`。
- **早期调试**：QEMU virt 的 PL011 UART；编译期开关控制，仍保持无格式库、
  有界等待的原则。
- **平台信息**：`fdt` 指针直接传递；memory map、CPU 列表等由后续的
  platform provider 从 FDT 或可选的静态 profile 生成。第一阶段可以只提供
  FDT 透传和固定内存 profile，不先写完整 FDT 解析器。
- **地址空间**：初始 MMU/页表策略尚未定论；payload 不应假设 AArch64 的
  初始页表布局会与 x86_64 相同。接口上通过 `arch_state` 扩展。

## 6. QEMU RISC-V 64 设计目标

尚未实现。

- **入口**：OpenSBI 之后的 S-mode；`a0` 为启动 hartid，`a1` 为 DTB。
- **CPU 启动**：SBI HSM `HART_START`。
- **关机/复位**：SBI SRST `SHUTDOWN` / `RESET`。
- **早期调试**：OpenSBI 调试控制台或 QEMU NS16550；由目标选择。
- **平台信息**：FDT 透传；hart 数量/hartid 列表可在后续从 FDT 或平台
  profile 获取。当前 x86_64 的 `cpus`/`memory_regions` 字段可直接复用。
- **地址空间**：openSBI 已经把机器带入 S-mode；kb 不需要实现 M-mode
  固件，不应把 OpenSBI 的逻辑放进 kb。

## 7. 平台信息与 DTS 决策

当前决策是：**v1 不实现通用 DTS 解析器**。

理由和边界：

1. 第一个目标是 QEMU x86_64，没有 DTS 需求；
2. AArch64/RISC-V 第一阶段真正需要的信息是 kernel 所在内存、CPU
   数量/ID、以及可能的 UART 基址；这些可以由具体 QEMU 目标的内存 profile
   提供，或按需从 DTB 读少量字段；
3. 通用 DTS 解析器会引入字符串比较、节点遍历、`/cpus`/`memory` 语义、
   32/64 位单元和兼容性判断等一整套依赖，容易在没有真实板卡之前过度设计；
4. 但完全丢掉 FDT 会限制未来真实固件和板卡支持，因此 boot info 保留
   `fdt` 原始指针和 `KB_FEATURE_FDT`，payload 或后续 platform provider 可以
   直接使用它；
5. 如果后续需要解析，建议把解析器放在独立 platform provider 中，先把
   “需要哪些字段”收敛清楚，再把结果填入 `kb_boot_info`，不要把 DTS 解析与
   最早期汇编入口耦合。

因此，v1 的 x86_64 使用 “Multiboot memory map + 编译期 QEMU profile”；
AArch64/RISC-V 使用 “FDT 透传 + 目标 profile/按需小解析” 的过渡方案。

## 8. 接口约定

| 接口 | 语义 |
|---|---|
| `kb_payload_entry(const struct kb_boot_info *)` | payload 必须实现的最终入口；kb 构造完 boot info 后调用 |
| `kb_cpu_start(cpu_id, stack_top, entry, arg)` | 启动一个 AP；异步返回，调用者等待 online |
| `kb_system_poweroff()` | 关闭系统；不返回 |
| `kb_system_reset()` | 复位系统；不返回 |
| `kb_debug_putc/puts/hex64()` | 早期调试输出；`KB_CONFIG_DEBUG=0` 时为空操作 |
| `KB_CONFIG_DEBUG` | 编译期调试开关；当前 target 的示例是 1 |
| `KB_CONFIG_CPU_COUNT` | x86_64 当前 CPU profile 数量 |

通用 API 名称跨架构保持不变；平台差异放入 `arch_state`、`features`、
`virt_mode` 和对应架构实现中。

## 9. 当前验证与下一步

### 9.1 已验证

- kt-demo 在 QEMU q35 下以 `SMP=1/4/8` 启动；
- x86_64 Multiboot1 路径、C handoff、boot info 字段和版本/size 校验；
- x86_64 AP INIT/SIPI 启动；4/8 CPU 的 scheduler/用户态回归通过；
- `KB_CONFIG_DEBUG=1/0` 编译期切换；
- `kb_system_reset()` 和 `kb_system_poweroff()` 在 QEMU 下的手动验证。

验证环境是本机 QEMU 和 kt-demo 的测试 harness；`kboot-lab` 没有独立的启动
payload/test runner。仓库的 Makefile 编译模块，并生成/编译单头。

### 9.2 后续顺序

1. QEMU AArch64：入口（EL2/EL1）、FDT 透传、PSCI CPU_ON/SYSTEM_OFF/SYSTEM_RESET、
   PL011 早期调试；同时扩展 `kb.h` 生成器和 kpackage support；
2. AArch64 VHE：仅在 EL2 路径实现，单独开关和验证；
3. QEMU RISC-V 64：OpenSBI 后 S-mode 入口、SBI HSM/SRST、FDT 透传、调试输出；
4. 运行期 CPU/memory 发现：ACPI MADT（x86_64）或 FDT（AArch64/RISC-V）按需评估；
5. 自动化 poweroff/reset 与多架构 boot smoke test。

## 10. 术语

- **payload**：kb 之后运行的内核或测试映像，当前是 kt-demo；
- **boot info**：`struct kb_boot_info`，规范化后的启动/平台信息；
- **BSP**：启动 CPU；**AP**：后续启动的 CPU；
- **VHE**：AArch64 Virtualization Host Extensions，可选的 EL2 宿主虚拟化模式；
- **平台 profile**：在编译期或目标描述中给出、运行时无法从 firmware 获得的
  平台常量（当前 x86_64 的 CPU 数量和 APIC ID 布局属于此类）。
