# kb 架构

`kb` 是固件/U-Boot/OpenSBI/QEMU loader 之后、payload 内核之前的早期启动库。
它把不同平台的“最早期入口”和“boot/platform 信息”收敛成一个明确边界，让
payload 不必在每一个内核里重新实现 Multiboot/FDT 入口、早期串口、AP 启动
和复位路径。

本文描述当前已实现的 x86_64、AArch64 和 RISC-V 64 原型。当前已在 QEMU q35
x86_64、QEMU virt AArch64 和 QEMU virt RISC-V 64 上验证。AArch64 的调研和
实现细节见 [docs/aarch64.md](aarch64.md)，RISC-V 64 的设计与实现记录见
[docs/riscv64.md](riscv64.md)，x86_64 的实现说明与测试见
[docs/x86_64.md](x86_64.md)。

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

ESP32 不在当前范围内。真实板卡（rk3588、sg2002、k3 等）也暂不验证；当前验证
QEMU x86_64、QEMU virt AArch64 和 QEMU virt RISC-V 64，均不修改
`avatar-next`。

### 1.2 平台矩阵

| 平台 | 入口/固件接口 | 当前状态 |
|---|---|---|
| QEMU q35 x86_64 | Multiboot1 | 已实现，在 kt-demo 中验证 1/4/8 CPU |
| QEMU virt AArch64 | raw ARM64 Image，x0 传 DTB；EL2/EL1 入口，FDT + PSCI | 已实现，`make smoke-aarch64` 验证 EL1/EL2/VHE、low/high、SMP |
| QEMU virt RISC-V 64 | raw binary，OpenSBI 后 S-mode，a0=hartid，a1=DTB；SBI HSM/SRST | 已实现，`make smoke-riscv64` 验证 low/high、SMP |

VHE 只对 AArch64 有意义，并且是可选能力。x86_64 没有 VHE；当前 x86_64
boot info 中 `virt_mode` 固定为 `KB_VIRT_NONE`。

## 2. 代码结构与依赖

```text
kboot-lab/
├── include/kb/
│   ├── kb.h          # 通用 API、boot info、CPU info、feature/virt 枚举
│   ├── config.h      # KB_CONFIG_DEBUG、CPU_COUNT、平台/ AArch64 配置等
│   ├── debug.h       # 早期调试输出接口
│   ├── x86_64.h      # x86_64 初始 GDT/页表/引导栈等架构资源
│   ├── aarch64.h     # AArch64 PSCI method、arch_state
│   └── riscv64.h     # RISC-V SBI/arch_state
├── platform/
│   ├── common/platform.h     # 平台描述符、内存窗口、console/PSCI/SBI 类型
│   ├── common/console.h      # PL011/8250 MMIO 调试后端
│   ├── qemu-virt-aarch64/platform.c
│   ├── qemu-virt-riscv64/platform.c
│   └── qemu-q35-x86_64/platform.c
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
├── arch/aarch64/
│   ├── entry.S       # ARM64 Image header、EL 选择、栈/BSS、MMU 切换、AP 入口
│   ├── vectors.S     # EL1/EL2 向量表、EL2 SMC PSCI proxy
│   ├── boot.c        # EL1/EL2/VHE 初始化、platform boot info、handoff
│   ├── mmu.c         # 按平台窗口构建初始 4 KiB granule 页表、low/high VMA
│   ├── psci.c        # PSCI HVC/SMC 调用
│   ├── ap.c          # PSCI CPU_ON、mailbox、AP C 入口
│   ├── debug.c       # PL011 早期调试
│   ├── power.c       # PSCI SYSTEM_OFF/RESET
│   └── internal.h    # AArch64 内部接口、栈/mailbox 常量
├── arch/riscv64/
│   ├── entry.S       # OpenSBI S-mode 入口、栈/BSS、MMU 切换、AP 入口
│   ├── trap.S        # 最小 S-mode trap 入口
│   ├── boot.c        # boot info 构造、handoff
│   ├── mmu.c         # Sv39 初始页表、low/high VMA
│   ├── sbi.c         # SBI BASE/HSM/SRST 调用
│   ├── ap.c          # SBI HSM hart_start、mailbox、AP C 入口
│   ├── debug.c       # NS16550A 调试封装
│   ├── power.c       # SBI SRST 关机/复位
│   └── internal.h    # RV64 内部接口、栈/mailbox 常量
├── tools/amalgamate.py  # 生成同时包含三个架构的单头
├── linker/kb_boot.ld # x86_64 boot linker fragment 源文件
├── linker/kb_boot_aarch64.ld # AArch64 boot linker fragment 源文件
├── linker/kb_boot_riscv64.ld # RISC-V 64 boot linker fragment 源文件
├── tests/x86_64-smoke   # QEMU x86_64 端到端 smoke payload/矩阵
├── tests/aarch64-smoke  # QEMU AArch64 端到端 smoke payload/矩阵
├── tests/riscv64-smoke  # QEMU RISC-V 64 端到端 smoke payload/矩阵
├── kpackage.toml     # kpm 包：generator + 三个 artifact
├── docs/architecture.md
├── Makefile          # 三架构模块编译检查 + single-header 生成/检查
└── README.md
```

唯一外部依赖是 `ktypes`。`kb` 不依赖 `kt`、`km` 或 `ks`；它只需要基础类型、
`NORETURN`、`offsetof`、`PACKED` 等宏。目标构建在 include 路径中提供
`ktypes.h`，并传入 `KB_CONFIG_*` 编译宏。

源码保持模块化架构；发布时 `tools/amalgamate.py` 把公共头、三个架构各自的
内部头、C 源和汇编源合并为单个 `build/single-header/kb.h`，Makefile 同时把
`linker/kb_boot.ld`、`linker/kb_boot_aarch64.ld` 和
`linker/kb_boot_riscv64.ld` 复制到发布目录。生成的单头里，三个架构的实现块
分别用 `__x86_64__` / `__aarch64__` / `__riscv && __riscv_xlen == 64` 条件
隔离，汇编以文件作用域的 `__asm__` 形式嵌入；C 实现和声明以
`KB_IMPLEMENTATION` 为边界，模块化源中的 include 不会泄漏到单头。kpm 包使用
`[generate]` 调用 `make single-header`，发布 `include/kb.h`、
`linker/kb_boot.ld`、`linker/kb_boot_aarch64.ld` 和
`linker/kb_boot_riscv64.ld` 四个 artifact。

`kt-demo` 通过 kpm 消费生成后的单头，并在 `ports/kb/kb_impl.c` 中定义
`KB_IMPLEMENTATION`。linker script 仍由 payload 持有：入口段位置、边界符号和
用户自定义输出段不在 kb 包内。kpm 会把已发布 `.ld` artifact 的目录放进自动
生成的 linker search prelude，所以 payload 的 link script 可以直接写
`INCLUDE "kb_boot.ld"`。

### 2.1 地址模型

x86_64 把物理加载地址和虚拟链接地址分开建模：

```text
KB_LOAD_BASE  = 物理加载基址（target/loader 语义）
KB_VMA_OFFSET = VA - PA
VA_BASE       = KB_LOAD_BASE + KB_VMA_OFFSET
```

- 整个 payload 镜像按 `VA_BASE` 链接；高地址构建时，payload 自己的输出段用
  `AT(ADDR(section) - KB_VMA_OFFSET)` 把 LMA 留在物理地址空间。
- payload 的 `_skernel`、`_start`、`_edata`、`_ebss` 和 C 指针使用 VMA。
- `kb_boot.ld` 为 boot 阶段提供 `__kb_pa_*` 物理别名，并断言物理映像布局、
  对齐和 1 GiB 初始映射范围。Multiboot header 的地址字段使用这些物理别名，
  而不是直接使用 VMA。
- 32 位和 64 位分页前的代码只使用物理别名；高地址模式下顺序为：在物理地址
  建立 low identity + high direct-map 页表 -> 打开分页 -> 在物理地址运行
  64 位 stub -> 跳到 VMA 的 64 位入口 -> 加载高地址 GDT/栈、清 BSS、调用 C。
- 高地址模式的 C 代码必须使用与 VMA 匹配的 code model；固定链接地址，不支持
  运行期 KASLR/重定位。
- `struct kb_boot_info` 本身及其指针字段指向 handoff 后的 VMA；
  `memory_regions` 数组里的 base/size 仍是物理地址/长度。

当前 `kt-demo` 的低地址 target 使用 `KB_LOAD_BASE=0x200000`、
`KB_VMA_OFFSET=0`；高地址 smoke target 使用
`KB_VMA_OFFSET=0xffff800000000000` 和 `-mcmodel=large`。两者都通过同一个
`kb_boot.ld` 和同一份单头。

## 3. Boot info ABI v1

payload 通过 `kb_payload_entry()` 收到一个指向 `struct kb_boot_info` 的指针。
该对象位于 kb 的静态存储中，在 payload 运行期间保持有效。

地址语义：`struct kb_boot_info` 本身及其所有指针字段都指向 handoff 后 payload
地址空间中的 VMA。`memory_regions` 数组中的 `base`/`size` 是物理内存地址/
长度，不是指针。高地址模式下，kb 会在构造 boot info 时把 Multiboot 的
cmdline、bootloader name 和 firmware_data 物理指针转换为对应的 VMA 别名。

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
  环境后才会同时设置 `KB_FEATURE_VHE` 和 `virt_mode = KB_VIRT_VHE`；EL1 启动
  或 EL2->EL1 下降时 `virt_mode` 保持 `KB_VIRT_NONE`。
- `arch`、`boot_protocol`、`virt_mode`：让 payload 在不假设编译期目标的情况下
  判断入口来源。
- `boot_cpu_id`：启动 CPU 的逻辑编号；当前 x86_64 为 0。
- `cpu_count` / `cpus`：逻辑 CPU 信息和硬件 ID。`cpus[cpu_id]` 的
  `hardware_id` 在 x86_64 是 APIC ID，在 AArch64 是 FDT 报告的 MPIDR，在 RISC-V
  则是 hartid。
- `memory_regions`：kb 将固件提供的 memory map 规范化为 64 位
  base/size + `KB_MEMORY_*` 类型。数组由 kb 复制，不是指向固件的原始数组。
  kb 不负责从 usable 区域中扣除 payload 镜像、boot info 所在页或模块内存；
  payload 必须自行保留这些区域。
- `fdt` / `fdt_size`：AArch64 透传 firmware 传入的原始 FDT 指针（`fdt_size` 当前为 0，表示 kb 未解析）；x86_64 当前为 NULL。
- `acpi_rsdp`：预留给 ACPI；x86_64 原型当前不扫描 ACPI，为 NULL。
- `firmware_data` / `firmware_data_size`：交给平台的原始 firmware 快照指针。
  x86_64 目前是 Multiboot info 本身的 VMA 别名，payload 可以读取 kb 未消费的
  字段；其中的内部指针仍是 bootloader 使用的物理地址。
- `arch_state`：架构私有状态。x86_64 指向 `struct kb_x86_64_boot_state`，
  其中包含初始 GDT、PML4 和引导栈信息；这些指针在高地址模式下是 VMA，不能
  直接写入 CR3/GDTR。AArch64 指向 `struct kb_aarch64_boot_state`，记录
  boot/current EL、VHE、PSCI method/proxy、物理 TTBR、向量/栈 VMA 和 DTB PA。

### 3.2 生命周期和所有权

- `kb_boot_info` 自身和 memory map 数组由 kb 保存，在 payload 的地址空间建立
  之后仍可访问（前提是 payload 没有覆盖 kb 所在的内核映像）。
- `platform_name` 是静态字符串；`cmdline`、`bootloader_name` 当前指向
  bootloader 提供的内存对应的 VMA 别名。它们只在 payload 重用那段物理内存
  之前有效。需要长期保存的 payload 必须先复制。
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
| ACPI / FDT | x86_64 当前均为 NULL |

AArch64 的平台信息来自 QEMU 传入的 DTB：

| 信息 | AArch64 当前来源 |
|---|---|
| memory map | `platform/qemu-virt-aarch64` 的静态 profile（RAM base/size 可由配置覆盖） |
| bootloader name / cmdline | platform profile 字段（QEMU 当前均为 NULL） |
| CPU 数量 / 硬件 ID | platform profile 的 `cpu_count` + `cpu_hw_base/cpu_hw_stride` |
| platform_name | platform profile 的 `name`（当前 `"qemu-virt"`） |
| PSCI conduit | platform profile 的 `psci_policy`（QEMU 为 AUTO，按 EL fallback） |
| firmware raw data | `x0` 传入的 DTB 的 VMA 别名（`fdt_size` 为 0） |
| ACPI | 当前为 NULL |

kb 不解析 DTS；平台信息由开发者或工具阅读 DTS 后填写到 platform profile。
x86_64 仍使用 Multiboot memory map 与 `platform/qemu-q35-x86_64`。

RISC-V 64 的平台信息来自 `platform/qemu-virt-riscv64`：

| 信息 | RISC-V 64 当前来源 |
|---|---|
| memory map | 静态 profile：OpenSBI 保留区 reserved + 其余 RAM usable |
| bootloader name / cmdline | platform profile 字段（当前均为 NULL） |
| CPU 数量 / 硬件 ID | `KB_CONFIG_CPU_COUNT` + `cpu_hw_base=0/stride=1`（hartid） |
| platform_name | 静态 `"qemu-virt"` |
| SBI 能力 | 运行时 `BASE.probe_extension` 探测 HSM/SRST |
| firmware raw data | 入口 `a1` 传入的 DTB 的 VMA 别名（`fdt_size` 为 0） |
| ACPI | 当前为 NULL |

## 4. x86_64 / QEMU q35 / Multiboot1

### 4.1 入口流程

```text
QEMU Multiboot1 loader
  │ EAX=0x2BADB002, EBX=multiboot info physical address
  ▼
entry.S: _start (32-bit, 物理地址执行，链接在 VMA)
  │ 保存 magic/info；加载最小 GDT 和 bootstrap stack
  │ 可选 K 心跳
  │ 建立 low identity + 可选 high direct-map 页表
  │ 打开 PAE；CR3=物理 pml4；打开 EFER.LME；CR0.PG
  ▼
boot64_phys (64-bit，仍在物理地址)
  │ 跳到链接 VMA 的 boot64_high
  ▼
boot64_high (高 VMA 或 identity)
  │ 加载高地址 GDT/栈；清零 BSS；可选 L 心跳
  ▼
kb_x86_64_bootstrap(magic, info_phys)
  │ 校验 Multiboot magic；解析 memory map/cmdline/loader name
  │ 构造 struct kb_boot_info（指针转为 VMA）
  │ 可选 C 侧早期调试摘要
  ▼
kb_payload_entry(&kb_boot_info)
```

`entry.S` 的 Multiboot header 在 `.text.boot` 开头，并通过
`kb_boot.ld` 的 `__kb_pa_*` 物理别名填写物理地址字段。因此链接器必须把
`.kb.boot.text`/`.kb.boot.data` 放在物理加载起点；在 identity 模式下物理
基址就是 `_skernel`，在高地址模式下 `_skernel` 是 VMA，物理基址由
`KB_LOAD_BASE` 和 fragment 断言决定。`kb_boot.ld` 还断言 Multiboot header
位于 `_skernel`、boot data 与 VMA 保持同一偏移，以及初始映射范围。

当前 `kt-demo` 的低地址 target 链接在 0x200000 并使用恒等映射；高地址 smoke
target 链接在 `0xffff800000200000`。`kb` 的独立仓库只做模块编译和生成检查，
完整链接/启动验证由消费方提供。

### 4.2 初始地址空间

- 2 MiB 大页把物理 0..1 GiB 建成低地址恒等映射，默认 WB；
- 当 `KB_VMA_OFFSET != 0` 时，再建立
  `[KB_VMA_OFFSET, KB_VMA_OFFSET + 1 GiB)` 的高地址直接映射，仍然映射物理
  0..1 GiB；offset 必须 2 MiB 对齐，1 GiB 窗口不能跨越 512 GiB 的 PML4
  边界，窗口跨一个 1 GiB 虚拟段时会使用第二张 PD；
- PDPT[3] 中映射 FEC00000（IOAPIC）和 FEE00000（LAPIC）所在窗口，使用
  uncached 属性；这个特殊映射位于低地址身份映射，内核可直接用物理 MMIO
  地址访问；
- 当前 QEMU 目标使用 256 MiB，因此初始映射足以容纳镜像和 BSS；镜像物理
  结束位置和 BSS 结束位置必须仍在物理 1 GiB 内；
- LAPIC 基址固定为 `0xFEE00000`，只支持 xAPIC MMIO，x2APIC 尚未实现。

高地址模式下，页表在分页前由 32 位代码建立，再切换到高 VMA；C 代码开始
执行时高低两个视图都已可用。payload 在进入自己的内存管理阶段后可以替换
PML4/页表；在此之前，kb 的映射是内核启动的共用基础。x86_64 初始 GDT 共
8 项，包含内核/user 段和一个 16 字节 TSS 描述符占用的两个槽位；TSS 的具体
内容由 payload 填写。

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
5. AP 从实模式 SIPI 向量进入 trampoline，建立自己的临时 GDT、进入长模式；
   AP 在物理地址下用 `__kb_pa_boot_pml4` 装入 kb 初始 PML4，随后切到高 VMA
   的 GDT/栈和 `kb_x86_64_ap_boot()`，并调用 `entry(cpu_id, arg)`；
6. 调用者仍需等待 AP 自己报告 online，然后才能继续。高地址模式下，
   mailbox 中的 `stack_top`/`entry` 是 VMA，调用者必须保证它们在 kb 初始
   高地址直接映射内（或者后续提供自己的 page-table root）。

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
- 不支持 x2APIC、不解析 ACPI/MADT；初始映射固定覆盖物理 0..1 GiB，镜像和
  BSS 必须落在其中；
- 高地址模式要求 `KB_VMA_OFFSET` 为 2 MiB 对齐的直接映射偏移，且 1 GiB
  映射窗口不能跨越 512 GiB 的 PML4 边界；payload 必须使用匹配 VMA 的 code
  model；
- 高地址模式是固定链接 VMA/PA 的模型，不支持 KASLR；boot stub 不是可任意
  物理重定位的 PIE；
- AP bring-up 依赖 BSP 的 APIC 已由内核初始化；
- 不提供完整的 GDT/TSS/页表所有权模型，初始资源仍通过架构头导出；
- 只验证 QEMU q35 + KVM/TCG，不验证真实 x86_64 板卡。

## 5. QEMU AArch64 / raw ARM64 Image / FDT / PSCI

已实现。详细调研和设计记录见 [docs/aarch64.md](aarch64.md)。当前实现要点：

- **入口**：QEMU virt 以 raw ARM64 Image 加载，`x0` 为 DTB 物理地址；镜像开头
  放置 64 字节 ARM64 Image header（`text_offset`、`image_size`、`magic` 由
  linker fragment 校验/填充）。支持 EL1 启动和 EL2 启动。
- **EL2 处理**：`KB_CONFIG_AARCH64_VHE=1` 且 `ID_AA64MMFR1_EL1.VH != 0` 时
  设置 `HCR_EL2.E2H/TGE` 保持 EL2；否则安装 EL2 向量表并下降到 EL1。
- **PSCI proxy**：EL2->EL1 模式下设置 `HCR_EL2.TSC`，EL1 的 SMC trap 到
  EL2，由 `vectors.S` 转发给 QEMU PSCI，再写回结果。`KB_CONFIG_AARCH64_EL2_PSCI_PROXY=0`
  可关闭；关闭后 PSCI method 标记为 NONE。
- **平台信息**：kb 运行时不解析 DTS。`platform/<name>/platform.c` 提供内存窗口、
  CPU 数量/MPIDR base+stride、调试串口、PSCI/GIC 策略和 `platform_name`；DTS
  由开发者/工具阅读后填入 profile。`x0` 传入的 DTB 仅作为原始指针透传到
  boot info 的 `fdt`/`firmware_data`（`fdt_size` 为 0）。
- **PSCI**：`CPU_ON`、`SYSTEM_OFF`、`SYSTEM_RESET`，以及 VERSION 的标准
  function ID；conduit 来自 platform profile 的 `psci_policy`（`AUTO` 时 EL2
  默认 SMC、EL1 默认 HVC）。无 PSCI 时 AP 启动返回不支持，关机/复位退化为
  `wfe`。
- **多核**：`kb_cpu_start()` 用 PSCI `CPU_ON` 启动 AP，context_id 是 mailbox
  物理地址；AP 入口按自己的 `CurrentEL` 处理 EL1/EL2/VHE，再切到调用方栈执行
  `entry(cpu_id, arg)`。mailbox 单槽，一次启动一个 AP。
- **地址空间**：4 KiB granule / 48-bit VA，TTBR0 恒等映射 `0..1 GiB` Device、
  `1..2 GiB` Normal；高地址模式额外把同一物理范围映射到
  `[KB_VMA_OFFSET, KB_VMA_OFFSET + 2 GiB)`。`KB_VMA_OFFSET` 2 MiB 对齐即可，
  非 1 GiB 对齐时跨 3 个 L1/L2 窗口。
- **调试**：QEMU virt PL011，默认基址 `0x09000000`，由
  `KB_CONFIG_AARCH64_DEBUG_UART_BASE` 覆盖。
- **关机/复位**：PSCI `SYSTEM_OFF` / `SYSTEM_RESET`；EL2->EL1 模式经 proxy。
- **不支持**：EL3 启动（明确报错）、真实板卡、52-bit VA、16K/64K granule、
  KASLR、完整 DTS/ACPI、GIC/定时器驱动（由 payload 负责）。

## 6. QEMU RISC-V 64 / OpenSBI / SBI

已实现；设计与实现记录见 [docs/riscv64.md](riscv64.md)。当前实现要点：

- **入口**：OpenSBI 之后的 S-mode，`a0` 为启动 hartid，`a1` 为 DTB 物理地址；
  第一版使用 raw binary，入口固定在 `0x80200000`；
- **平台信息**：`platform/qemu-virt-riscv64/platform.c` 静态提供 RAM/device
  窗口、CPU/hartid、NS16550A 调试串口和 SBI 电源策略；运行时不解析 DTS，
  DTB 仅原始指针透传；boot info 区分 OpenSBI 保留区与可用 RAM；
- **CPU 启动**：SBI HSM `hart_start`，AP 入口在 S-mode 复用 BSP 的页表；
- **关机/复位**：SBI SRST `SHUTDOWN` / `COLD_REBOOT`；
- **地址空间**：Sv39，4 KiB 页 / 2 MiB megapage，支持 low/high VMA；
- **早期调试**：QEMU virt NS16550A（`0x10000000`），与 AArch64 共用
  `platform/common/console.h` 后端；
- **Linker**：`linker/kb_boot_riscv64.ld`，物理别名和
  `KB_PHYS_MAP_BASE/END` 限制与 AArch64 对齐；入口无 RISC-V Image header；
- **不实现**：M-mode 固件、SBI 服务端、运行期 DTS/ACPI、Sv48/Sv57、真实板卡、
  PLIC/AIA/定时器驱动（由 payload 负责）。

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

因此当前决策进一步收紧为：**kb 运行时不解析 DTS**。平台资源由
`platform/<name>/platform.c` 静态描述，DTS 只作为开发者/工具填写 profile 的参考；
boot info 仍保留 `fdt` 原始指针和 `KB_FEATURE_FDT`，payload 需要时可以自行解析。
x86_64 继续使用 Multiboot memory map；AArch64/RISC-V 使用静态 platform profile。

## 8. 接口约定

| 接口 | 语义 |
|---|---|
| `kb_payload_entry(const struct kb_boot_info *)` | payload 必须实现的最终入口；kb 构造完 boot info 后调用 |
| `kb_cpu_start(cpu_id, stack_top, entry, arg)` | 启动一个 AP；异步返回，调用者等待 online |
| `kb_system_poweroff()` | 关闭系统；不返回 |
| `kb_system_reset()` | 复位系统；不返回 |
| `kb_debug_putc/puts/hex64()` | 早期调试输出；`KB_CONFIG_DEBUG=0` 时为空操作 |
| `KB_CONFIG_DEBUG` | 编译期调试开关；当前 target 的示例是 1 |
| `KB_CONFIG_PLATFORM` | 选择 platform profile；默认按架构选 QEMU 平台 |
| `KB_CONFIG_CPU_COUNT` | 平台 CPU 数量/profile；AArch64 默认 CPU/栈数组容量 |
| `platform/<name>/platform.c` | 平台静态 profile：内存窗口、CPU、UART、PSCI/GIC |
| `KB_CONFIG_AARCH64_VHE` | AArch64 是否在 EL2 + VH=1 时启用 VHE（默认 0） |
| `KB_CONFIG_AARCH64_EL2_PSCI_PROXY` | EL2->EL1 是否安装 SMC PSCI proxy（默认 1） |
| `KB_CONFIG_AARCH64_GICV3` | 从 EL2 启动时是否设置 ICC_SRE_EL2.Enable（默认 0） |
| `KB_PLATFORM_QEMU_VIRT_RISCV64` | QEMU virt RISC-V 64 platform profile |
| `KB_CONFIG_RISCV64_MAX_CPUS` | RV64 CPU/栈数组容量；默认 `KB_CONFIG_CPU_COUNT` |
| `KB_CONFIG_RISCV64_DEBUG_UART_BASE` | RV64 NS16550A 基址，默认 `0x10000000` |
| `KB_BOOT_PROTOCOL_SBI` | OpenSBI/其他 SBI 固件的 RISC-V 交接协议值 |
| `KB_LOAD_BASE` | payload 链接器/目标配置提供的物理加载基址 |
| `KB_VMA_OFFSET` | payload 链接器/目标配置提供的 VA - PA 偏移 |
| `kb_boot.ld` | x86_64 boot linker fragment；定义物理别名和地址约束断言 |
| `kb_boot_aarch64.ld` | AArch64 boot linker fragment；Image header/物理别名/范围断言 |
| `kb_boot_riscv64.ld` | RISC-V 64 boot linker fragment；raw entry/物理别名/范围断言 |
| `KB_PHYS_MAP_BASE/END` | target 提供的 AArch64 初始物理映射范围；QEMU 默认 `0x40000000..0x80000000` |
| `KB_IMAGE_TEXT_OFFSET` | 可选覆盖 Image header 的 `text_offset`（默认 `KB_LOAD_BASE & 0x1FFFFF`） |

通用 API 名称跨架构保持不变；平台差异放入 `arch_state`、`features`、
`virt_mode` 和对应架构实现中。

## 9. 当前验证与下一步

### 9.1 已验证

- kt-demo 在 QEMU q35 下以 `SMP=1/4/8` 启动；
- x86_64 Multiboot1 路径、C handoff、boot info 字段和版本/size 校验；
- x86_64 AP INIT/SIPI 启动；4/8 CPU 的 scheduler/用户态回归通过；
- `KB_CONFIG_DEBUG=1/0` 编译期切换；
- `kb_system_reset()` 和 `kb_system_poweroff()` 在 QEMU 下的手动验证；
- 高地址 smoke target 以 `KB_VMA_OFFSET=0xffff800000000000` 启动，验证 C
  入口、boot info 指针、BSS/页表切换和 AP 进入高地址代码；另以非 1 GiB
  对齐的 2 MiB offset 手动验证双 PD 映射路径；
- AArch64 `make smoke-aarch64`：raw Image + DTB，EL1、EL2->EL1 PSCI proxy、
  EL2+VHE（`-cpu max`）、EL1 下 VHE 选项回退、low/high VMA、非 1 GiB 对齐的
  2 MiB VMA offset、PSCI CPU_ON SMP 均通过；EL3 检测路径在代码中明确报错并
  停机（本机 QEMU 的 `secure=on` 测试未能实际把 guest 置于 EL3）；
- RISC-V 64 `make smoke-riscv64`：raw binary + OpenSBI，low/high VMA、非 1 GiB
  对齐的 high VMA offset、SBI HSM SMP、SBI SRST 关机均通过；
- x86_64 `make smoke-x86_64`：Multiboot ELF，low/high VMA、非 1 GiB 对齐的
  high VMA offset、xAPIC INIT/SIPI AP 启动均通过。

验证环境是本机 QEMU 和 kt-demo 的测试 harness；`kboot-lab` 没有独立的启动
payload/test runner。仓库的 Makefile 编译模块，并生成/编译单头。

### 9.2 后续顺序

1. AArch64 真实板卡：新增 `platform/rk3588-aarch64` 等静态 profile，并泛化
   linker/初始映射约束到非 QEMU 物理布局；
2. RISC-V 64 真实板卡 / Sv48 / AIA / 非连续 hartid；
3. 运行期 CPU/memory 发现：ACPI MADT（x86_64）；AArch64/RISC-V 初期坚持
   静态 profile；
4. 自动化 reset 测试与把 AArch64 smoke 矩阵纳入更大回归。

## 10. 术语

- **payload**：kb 之后运行的内核或测试映像，当前是 kt-demo；
- **boot info**：`struct kb_boot_info`，规范化后的启动/平台信息；
- **BSP**：启动 CPU；**AP**：后续启动的 CPU；
- **VHE**：AArch64 Virtualization Host Extensions，可选的 EL2 宿主虚拟化模式；
- **平台 profile**：在编译期或目标描述中给出、运行时无法从 firmware 获得的
  平台常量（当前 x86_64 的 CPU 数量和 APIC ID 布局属于此类）。
