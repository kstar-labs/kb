# kboot-lab

`kboot-lab` 是早期启动库 `kb` 的独立仓库。`kb` 位于固件/U-Boot/OpenSBI/QEMU
loader 之后、payload 内核之前，负责最早期入口、统一 boot info、编译期可选
的串口调试、CPU bring-up 和系统复位/关机。

`kb` **不是 bootloader**：它不加载镜像，不实现存储、网络或文件系统，也不替代
U-Boot/OpenSBI。当前实现 QEMU x86_64、QEMU AArch64 `virt` 和 QEMU RISC-V 64
`virt`；RISC-V 64 的设计与实现记录见 [docs/riscv64.md](docs/riscv64.md)。

## 当前状态

- **源码形态**：采用 platform-first 结构：`platform/` 放板级/SoC 静态 profile，
  `arch/` 放架构通用实现，`include/kb/` 放公共头。`make single-header` 通过
  `tools/amalgamate.py` 生成发布用单头 `build/single-header/kb.h`。同一个单头
  同时包含 x86_64、AArch64 和 RISC-V 64 后端，由编译器预定义宏（`__x86_64__` /
  `__aarch64__` / `__riscv`）选择架构实现，由 `KB_CONFIG_PLATFORM` 选择平台
  profile；并生成 `kb_boot.ld`、`kb_boot_aarch64.ld`、`kb_boot_riscv64.ld`
  三个链接器片段。kpm 发布 `include/kb.h`、`linker/kb_boot.ld`、
  `linker/kb_boot_aarch64.ld`、`linker/kb_boot_riscv64.ld` 四个 artifact。
- **地址模型**：三个架构都支持物理加载地址 `KB_LOAD_BASE` 与虚拟偏移
  `KB_VMA_OFFSET` 分离。identity（offset=0）和 high-half 都支持；高地址模式
  下启动代码在分页前只使用 linker fragment 提供的 `__kb_pa_*` 物理别名，
  分页后切换到链接 VMA。
- **QEMU q35 x86_64 / Multiboot1**：已实现。原型先在 `kt-demo` 中开发并运行，
  在 1/4/8 CPU 下通过启动回归。
- **QEMU virt AArch64 / raw ARM64 Image**：已实现。支持 EL1 启动、EL2->EL1
  下降（带 EL2 SMC PSCI proxy）、可选 VHE（`KB_CONFIG_AARCH64_VHE`）、PSCI
  `CPU_ON`/`SYSTEM_OFF`/`SYSTEM_RESET`、PL011 早期调试，以及 low/high VMA。
  平台资源由 `platform/qemu-virt-aarch64` 的静态 profile 提供。
- **QEMU virt RISC-V 64 / OpenSBI / SBI**：已实现。S-mode 入口（`a0=hartid`、
  `a1=DTB`）、Sv39 low/high VMA、SBI HSM `hart_start`、SRST 关机/复位、
  NS16550A 早期调试；平台资源由 `platform/qemu-virt-riscv64` 的静态 profile 提供。
- **早期调试**：编译期开关 `KB_CONFIG_DEBUG`。x86_64 写 COM1；AArch64 写 QEMU
  virt PL011；RISC-V 写 QEMU virt NS16550A（`0x10000000`）。
- **多核**：x86_64 通过 xAPIC INIT/SIPI；AArch64 通过 PSCI `CPU_ON`，AP 入口
  会按自己的 `CurrentEL` 处理 EL1/EL2/VHE；RISC-V 通过 SBI HSM `hart_start`。
- **关机/复位**：x86_64 使用 QEMU q35 端口；AArch64 使用 PSCI `SYSTEM_OFF` /
  `SYSTEM_RESET`；RISC-V 使用 SBI SRST `SHUTDOWN` / `COLD_REBOOT`。没有对应
  固件服务时退化为 `wfe`/`wfi` 循环。
- **平台信息**：x86_64 来自 Multiboot memory map + `platform/qemu-q35-x86_64`；
  AArch64 来自 `platform/qemu-virt-aarch64`；RISC-V 来自
  `platform/qemu-virt-riscv64` 的静态 profile（内存窗口、CPU/hartid 列表、UART、
  SBI 策略）。**运行时不解析 DTS**：DTS 由开发者/工具阅读后填写到 platform
  profile；firmware 在 x0（AArch64）或 a1（RISC-V）传入的 DTB 只作为原始指针
  透传给 payload，`fdt_size` 当前为 0（kb 未解析）。
- **尚未实现**：AArch64 EL3 启动、真实开发板（RK3588 等）、RISC-V Sv48/Sv57/
  AIA、52-bit VA/16K/64K granule、KASLR/运行期重定位、运行期 DTS/ACPI 解析、
  GIC/PLIC/定时器驱动（由 payload 负责）、stage-2/KVM。

本仓库是正常模块化源码；单头和 linker fragment 在发布包装时生成，不把
生成后的 `include/kb.h` 当作源文件。详细设计、地址模型、边界和 boot info ABI
见 [docs/architecture.md](docs/architecture.md)、
[docs/aarch64.md](docs/aarch64.md) 与 [docs/riscv64.md](docs/riscv64.md)。

## 目录

```text
include/kb/            公共头：API、boot info、debug、x86_64/aarch64/riscv64 架构头
platform/common/       平台描述符、内存窗口、console/PSCI/SBI/power 类型
platform/qemu-virt-aarch64/ QEMU virt AArch64 静态平台 profile
platform/qemu-virt-riscv64/ QEMU virt RISC-V 64 静态平台 profile
platform/qemu-q35-x86_64/   QEMU q35 x86_64 静态平台 profile
arch/x86_64/           Multiboot 入口、AP trampoline、boot/ap/debug/power 实现
arch/aarch64/          入口/向量、MMU、PSCI、AP、debug、power 实现
arch/riscv64/          入口/trap、MMU、SBI、AP、debug、power 实现
tools/amalgamate.py    把三个架构的模块化源码生成同一个单头
linker/kb_boot.ld      x86_64 boot linker fragment 源文件
linker/kb_boot_aarch64.ld AArch64 boot linker fragment 源文件
linker/kb_boot_riscv64.ld RISC-V 64 boot linker fragment 源文件
docs/architecture.md   架构与 ABI
docs/aarch64.md        AArch64/QEMU virt 调研与实现方案
docs/riscv64.md        RISC-V 64/QEMU virt 架构设计与实现记录
kpackage.toml          kpm 包：generator + artifact；依赖 ktypes
Makefile               模块编译检查 + single-header 生成/检查
```

唯一外部依赖是 `ktypes`。

## 编译检查

本仓库不是独立的可启动 image：它需要 payload 和链接脚本一起链接。源码可以
分别按模块编译；发布文件由 generator 生成：

```sh
# 并排仓库布局：../ktypes/include
make check                    # 三个架构的模块编译 + 生成并编译三架构单头
make check ARCH=x86_64        # 只检查 x86_64
make check ARCH=aarch64       # 只检查 AArch64
make check ARCH=riscv64       # 只检查 RISC-V 64
make single-header            # 生成 build/single-header/{kb.h,kb_boot*.ld}

# 显式指定 ktypes 和编译期配置
make check KB_CONFIG_DEBUG=1 KB_CONFIG_CPU_COUNT=4 \
  KTYPES_INCLUDE=/path/to/ktypes/include
```

`make clean` 清除 `build/`。AArch64 检查需要 `aarch64-linux-gnu-gcc`；
RISC-V 64 检查自动优先使用 `riscv64-linux-gnu-gcc`，找不到时回退到
`riscv64-linux-musl-gcc`。`make smoke-aarch64` / `make smoke-riscv64` 会构建并
运行对应的最小 QEMU smoke payload（需要 `qemu-system-aarch64` /
`qemu-system-riscv64`）。

## 接入约定

对最终消费者来说，kpm 包 `kb` 发布四个 artifact：
`include/kb.h`、`linker/kb_boot.ld`、`linker/kb_boot_aarch64.ld`、
`linker/kb_boot_riscv64.ld`。消费者需要：

1. 通过 kpm 使用包（support 为
   `x86_64/qemu-q35/multiboot1`、`aarch64/qemu-virt/arm64-image` 或
   `riscv64/qemu-virt/sbi`）；kpm 会把 `.ld` artifact 所在目录放进自动生成的
   link prelude，payload 的 link script 可以直接写 `INCLUDE "kb_boot.ld"`、
   `INCLUDE "kb_boot_aarch64.ld"` 或 `INCLUDE "kb_boot_riscv64.ld"`；
2. 在恰好一个 C 翻译单元定义 `KB_IMPLEMENTATION` 并 include `kb.h`，其它翻译
   单元只 include `kb.h`；单头会根据目标编译器自动选择 x86_64、AArch64 或
   RISC-V 64 实现；
3. 通过 target config/链接器符号提供 `KB_LOAD_BASE` 和 `KB_VMA_OFFSET`；
4. 定义 `void kb_payload_entry(const struct kb_boot_info *info)`；
5. 提供 `ktypes.h` 的 include 路径，并按目标传入 `KB_CONFIG_*` 和匹配 VMA
   的 code model（x86_64 identity 常用 `-mcmodel=small`，高地址常用
   `-mcmodel=large`；AArch64 使用 `-fno-pic -fno-pie`，默认 small code model
   即可，建议加 `-mgeneral-regs-only -mno-outline-atomics -ffixed-x18`；
   RISC-V 使用 `-march=rv64imac -mabi=lp64 -mcmodel=medany -mno-relax
   -msmall-data-limit=0`）。

### x86_64 / Multiboot1

payload link script 设置 `. = KB_LOAD_BASE + KB_VMA_OFFSET; _skernel = .;`，然后
`INCLUDE "kb_boot.ld"`，并定义 `_edata`、`_ebss`、`__bss_start`、
`__bss_end`。高地址构建时，payload 自己的输出段必须使用
`AT(ADDR(section) - KB_VMA_OFFSET)`。

`kb_boot.ld` 提供物理别名和地址约束断言，例如 `__kb_pa_boot_pml4`、
`__kb_vma_offset`、`__kb_high_pml4_index`。kb 的 Multiboot header 使用这些
物理别名；`_skernel`、`_start`、`GDT/PML4/stack` 符号则是链接 VMA。
x86_64 当前额外导出初始 GDT、PML4 和 bootstrap stack：

```c
extern uint64_t kb_x86_64_boot_gdt[8];
extern uint64_t kb_x86_64_boot_pml4[512];
extern uint8_t kb_x86_64_boot_stack_bottom[];
extern uint8_t kb_x86_64_boot_stack_top[];
```

### AArch64 / QEMU virt

payload link script 同样设置 `. = KB_LOAD_BASE + KB_VMA_OFFSET;
_skernel = .;`，然后 `INCLUDE "kb_boot_aarch64.ld"`，并定义 `_edata`、`_ebss`、
`__bss_start`、`__bss_end`。QEMU virt 常用：

```text
KB_LOAD_BASE  = 0x40080000
KB_VMA_OFFSET = 0x0000000000000000            (low)
KB_VMA_OFFSET = 0xffff000000000000            (high)
```

高地址构建时 payload 自己的输出段同样使用
`AT(ADDR(section) - KB_VMA_OFFSET)`。镜像开头必须是 raw ARM64 Image header；
`kb_boot_aarch64.ld` 放置 kb 的 header/入口/向量，并校验 `KB_LOAD_BASE`、
`KB_VMA_OFFSET`、BSS 和初始物理映射范围。物理映射范围由 target 通过
`KB_PHYS_MAP_BASE` / `KB_PHYS_MAP_END` 提供（QEMU 默认
`0x40000000..0x80000000`）；Image header 的 `text_offset` 默认按
`KB_LOAD_BASE & 0x1FFFFF` 推导，也可用 `KB_IMAGE_TEXT_OFFSET` 覆盖。RK3588
这类平台可传：

```text
KB_LOAD_BASE      = 0x00400000
KB_VMA_OFFSET     = 0xffff000000000000
KB_PHYS_MAP_BASE  = 0
KB_PHYS_MAP_END   = 0x100000000
```

kb 额外提供物理别名，例如
`__kb_pa_entry`、`__kb_pa_bss_start`、`__kb_pa_boot_stack_top`、
`__kb_pa_ttbr0_root`、`__kb_pa_ttbr1_root`、`__kb_pa_boot_info`、
`__kb_pa_saved_dtb`。

QEMU 应以 raw Image 启动：`qemu-system-aarch64 -kernel kernel.bin`。此时 `x0`
是 DTB 物理地址；kb **不解析** DTB，只把它的 VMA 别名填到 `fdt`/`firmware_data`
（`fdt_size` 为 0），payload 需要时自行解析。CPU 列表、内存 map、UART、PSCI
策略都来自 platform profile。AArch64 boot info 中 `arch=KB_ARCH_AARCH64`、
`boot_protocol=KB_BOOT_PROTOCOL_ARM64_IMAGE`；`arch_state` 指向
`struct kb_aarch64_boot_state`（见 `include/kb/aarch64.h`）。

平台与 AArch64 编译期配置（均可在包含 `kb.h` 前用 `-D` 覆盖）：

```text
KB_CONFIG_PLATFORM                 0=auto（默认，按架构选 QEMU 平台）
                                   1=qemu-q35-x86_64
                                   2=qemu-virt-aarch64
                                   3=rk3588-aarch64（尚未实现 profile）
                                   4=qemu-virt-riscv64
KB_CONFIG_PLATFORM_RAM_BASE        AArch64 QEMU 默认 0x40000000；RV64 默认 0x80000000
KB_CONFIG_PLATFORM_RAM_SIZE        QEMU virt profile 的 RAM 大小，默认 0x10000000
KB_CONFIG_AARCH64_VHE              0: 默认不启用；1: EL2 且 VH=1 时启用 VHE
KB_CONFIG_AARCH64_EL2_PSCI_PROXY   1: EL2->EL1 时安装 SMC PSCI proxy
KB_CONFIG_AARCH64_DEBUG_UART_BASE  0x09000000
KB_CONFIG_AARCH64_GICV3            0: 从 EL2 启动时是否设置 ICC_SRE_EL2.Enable
KB_CONFIG_AARCH64_MAX_CPUS         默认沿用 KB_CONFIG_CPU_COUNT
KB_CONFIG_CPU_COUNT                平台 profile 的 CPU 数量（无 DTS 运行期发现）
```

AArch64 初始映射由 platform profile 的 `normal_regions`/`device_regions` 决定；
QEMU virt 默认把 `0..RAM_BASE` 映射为 Device、把 RAM 区域映射为 Normal，
使用 4 KiB granule / 48-bit VA 和 2 MiB block descriptor。高地址模式再把同样
物理窗口映射到 `KB_VMA_OFFSET`。PSCI conduit 来自平台 profile 的 `psci_policy`
（`AUTO` 时 EL2 默认 SMC、EL1 默认 HVC）；无 PSCI 时 `kb_cpu_start()` 返回
`KB_ERR_UNSUPPORTED`，关机/复位退化为 `wfe` 循环。EL3 启动会明确报错并停机。

### RISC-V 64 / QEMU virt

payload link script 同样设置 `. = KB_LOAD_BASE + KB_VMA_OFFSET; _skernel = .;`，
然后 `INCLUDE "kb_boot_riscv64.ld"`，并定义 `_edata`、`_ebss`、`__bss_start`、
`__bss_end`。QEMU virt 常用：

```text
KB_LOAD_BASE      = 0x80200000
KB_VMA_OFFSET     = 0x0000000000000000          (low)
KB_VMA_OFFSET     = 0xffffffc000000000          (high, Sv39)
KB_PHYS_MAP_BASE  = 0
KB_PHYS_MAP_END   = 0x90000000                 (RAM base 0x80000000 + 256 MiB)
```

镜像以 raw binary 加载（没有 RISC-V Image header），入口在文件开头。OpenSBI
以 `a0 = boot hartid`、`a1 = DTB 物理地址` 进入 S-mode；kb 不解析 DTB，只把
DTB 的 VMA 别名填入 `fdt`/`firmware_data`（`fdt_size` 为 0）。boot info 的
`arch=KB_ARCH_RISCV64`、`boot_protocol=KB_BOOT_PROTOCOL_SBI`；`arch_state` 指向
`struct kb_riscv64_boot_state`（见 `include/kb/riscv64.h`）。内存 map 区分
OpenSBI 保留区（`0x80000000..0x801FFFFF`）与可用 RAM。

RISC-V 平台与编译期配置：

```text
KB_CONFIG_PLATFORM                 4=qemu-virt-riscv64（自动按架构选择）
KB_CONFIG_PLATFORM_RAM_BASE        RV64 默认 0x80000000
KB_CONFIG_PLATFORM_RAM_SIZE        默认 0x10000000
KB_CONFIG_RISCV64_MAX_CPUS         默认沿用 KB_CONFIG_CPU_COUNT
KB_CONFIG_RISCV64_DEBUG_UART_BASE  默认 0x10000000
```

SBI 使用 BASE/HSM/SRST 扩展：`kb_cpu_start()` 通过 HSM `hart_start` 启动 AP；
`kb_system_poweroff()` / `kb_system_reset()` 通过 SRST 关机/复位。初始映射为
Sv39、4 KiB 页、2 MiB megapage，由 platform profile 的 normal/device 窗口决定。

## QEMU smoke 测试

仓库内的 `tests/aarch64-smoke` 使用生成的单头和 linker fragment，构建一个
最小 raw Image payload，打印 boot info/arch_state、启动 CPU1，然后通过 PSCI
关机。覆盖 EL1、EL2->EL1 proxy、VHE、low/high VMA 和 SMP：

```sh
make smoke-aarch64
```

`tests/riscv64-smoke` 构建 raw RV64 payload，覆盖 low/high VMA、非 1 GiB 对齐
的 high VMA offset 和 SBI HSM SMP，最后通过 SBI SRST 关机：

```sh
make smoke-riscv64
```

测试脚本会检查串口输出中的 `TEST: PASS` 和 QEMU 退出状态。

## 已知限制

- x86_64 平台 profile 固定为 `qemu-q35`，CPU 数量来自编译期
  `KB_CONFIG_CPU_COUNT`，APIC ID 按连续编号假设；
- x86_64 初始页表覆盖物理 0..1 GiB；高地址模式额外建立
  `[KB_VMA_OFFSET, KB_VMA_OFFSET + 1 GiB)` 的直接映射。`KB_VMA_OFFSET`
  必须 2 MiB 对齐，且 1 GiB 映射窗口不能跨越 512 GiB 的 PML4 边界；
- AArch64 当前只提供 `qemu-virt-aarch64` 平台 profile，使用 4 KiB granule /
  48-bit VA；初始映射由 platform profile 的物理窗口决定（QEMU 默认
  `0..0x40000000` Device、`0x40000000..0x50000000` Normal）。新增平台时需要
  在 `platform/<name>/platform.c` 中填写窗口、CPU、UART 和 PSCI/GIC 策略；
- RISC-V 当前只提供 `qemu-virt-riscv64` 平台 profile，使用 Sv39、4 KiB 页和
  2 MiB megapage；初始映射为 `0..0x80000000` Device、`0x80000000..RAM_END`
  Normal。第一版不支持 Sv48/Sv57、AIA、真实板卡和非连续 hartid 列表；
- 三个架构的高地址模式都是固定链接 VMA/PA 的模型，不支持 KASLR 或运行期
  重定位；payload 必须使用与链接 VMA 匹配的 code model；
- kb 运行时不解析 DTS/ACPI；DTB 仅做原始指针透传。平台信息由开发者或工具
  阅读 DTS 后手写进 platform profile。GIC/PLIC/AIA/定时器驱动由 payload 负责；
- AArch64 第一阶段只支持 EL1/EL2->EL1/EL2+VHE，不支持 EL3 启动；RISC-V
  只支持 OpenSBI S-mode，不实现 M-mode/SBI 服务端；AP 启动顺序与 x86_64
  相同，一次只启动一个；
- xAPIC MMIO、BSP LAPIC 已初始化是 x86_64 `kb_cpu_start()` 的前置条件；
- 复位/关机在 x86_64 上只针对 QEMU q35；AArch64 依赖 PSCI，RISC-V 依赖
  SBI SRST；
- 单头中的实现按目标编译器选择，不能在同一编译单元同时启用多个架构后端。

## 许可

MIT，见 [LICENSE](LICENSE)。
