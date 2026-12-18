# kboot-lab

`kboot-lab` 是早期启动库 `kb` 的独立仓库。`kb` 位于固件/U-Boot/OpenSBI/QEMU
loader 之后、payload 内核之前，负责最早期入口、统一 boot info、编译期可选
的串口调试、CPU bring-up 和系统复位/关机。

`kb` **不是 bootloader**：它不加载镜像，不实现存储、网络或文件系统，也不替代
U-Boot/OpenSBI。当前阶段只实现 QEMU x86_64；QEMU AArch64 和 RISC-V 64 是后续
目标，真实板卡和 VHE 暂未实现或验证。

## 当前状态

- **源码形态**：`include/kb/` 和 `arch/x86_64/` 是正常的多文件库结构；
  `make single-header` 通过 `tools/amalgamate.py` 生成发布用单头
  `build/single-header/kb.h`，kpm artifact 只有 `include/kb.h` 一个文件。
- **QEMU q35 x86_64 / Multiboot1**：已实现。原型先在 `kt-demo` 中开发并运行，
  在 1/4/8 CPU 下通过启动回归；现在 `kt-demo` 通过 kpm 消费本仓库。
- **早期调试**：编译期开关 `KB_CONFIG_DEBUG`，x86_64 直接在 COM1 输出原始
  心跳和 boot info 摘要。
- **多核**：`kb_cpu_start()` 通过 xAPIC INIT/SIPI 启动 AP。
- **关机/复位**：`kb_system_poweroff()` / `kb_system_reset()`，当前使用
  QEMU q35 端口。
- **平台信息**：当前由 Multiboot memory map 和编译期 QEMU profile 组成；
  FDT/ACPI 字段已预留，尚未实现解析。
- **QEMU AArch64 / RISC-V 64**：尚未实现。
- **AArch64 VHE**：可选设计目标，尚未实现。

本仓库是正常模块化源码；单头只在发布时生成，不是源文件。kpm 的
`[generate]` 阶段运行 `make single-header`，产物映射为 vendor 里的
`kb/include/kb.h`。完整设计、边界、boot info ABI、平台限制和下一步见
[docs/architecture.md](docs/architecture.md)。

## 目录

```text
include/kb/         公共头：API、boot info、debug 接口、x86_64 资源声明
arch/x86_64/        entry.S/AP trampoline、boot/ap/debug/power C 实现、内部头
tools/amalgamate.py 把模块化源码生成单头发布文件
docs/architecture.md
kpackage.toml       kpm 包：generator + artifact；依赖 ktypes
Makefile            模块编译检查 + single-header 生成/检查
```

唯一外部依赖是 `ktypes`。

## 编译检查

本仓库目前还不是独立的可启动 image：它需要 payload 和链接脚本一起链接。
源码可以分别按模块编译；发布单头由 generator 生成：

```sh
# 并排仓库布局：../ktypes/include
make check                    # 模块编译 + 生成单头并编译检查
make single-header            # 只生成 build/single-header/kb.h

# 显式指定 ktypes 和编译期配置
make check KB_CONFIG_DEBUG=1 KB_CONFIG_CPU_COUNT=4 \
  KTYPES_INCLUDE=/path/to/ktypes/include
```

`make clean` 清除 `build/`。`make check` 先编译 `include/kb/` + `arch/x86_64/`
各模块，再生成并编译单头。完整启动验证在 kt-demo 中进行。`kt-demo` 的 target
descriptor 提供 `KB_CONFIG_CPU_COUNT`（来自 `SMP`）和 `KB_CONFIG_DEBUG`，并在
Makefile 中把这些配置追加为编译宏。

## 接入约定

对最终消费者来说，kpm 包 `kb` 只有一个生成 artifact `include/kb.h`。消费者需要：

1. 通过 kpm 使用包（当前 support 为 `x86_64/qemu-q35/multiboot1`），或使用
   `make single-header` 生成的单头；
2. 在恰好一个 C 翻译单元定义 `KB_IMPLEMENTATION` 并 include `kb.h`，其它翻译
   单元只 include `kb.h`；
3. 提供 ELF 入口 `_start` 对应的链接布局，尤其是 `.text.boot`、`.data.boot`
   和 `_skernel`/`_edata`/`_ebss`（x86_64 Multiboot 目标）；
4. 定义 `void kb_payload_entry(const struct kb_boot_info *info)`；
5. 提供 `ktypes.h` 的 include 路径，并按目标传入 `KB_CONFIG_*`。

x86_64 当前额外导出初始 GDT、PML4 和 bootstrap stack：

```c
extern uint64_t kb_x86_64_boot_gdt[8];
extern uint64_t kb_x86_64_boot_pml4[512];
extern uint8_t kb_x86_64_boot_stack_bottom[];
extern uint8_t kb_x86_64_boot_stack_top[];
```

这些是过渡性的架构资源；payload 的 TSS 和用户页表可以使用它们，完整所有权
模型在后续版本中收敛。

## 已知限制

- x86_64 平台 profile 固定为 `qemu-q35`，CPU 数量来自编译期
  `KB_CONFIG_CPU_COUNT`，APIC ID 按连续编号假设；
- 初始页表只覆盖 0..1 GiB；
- xAPIC MMIO、BSP LAPIC 已初始化是 `kb_cpu_start()` 的前置条件；
- 复位/关机只针对 QEMU q35；
- 尚未实现 AArch64、RISC-V、VHE、ACPI 或 FDT 解析；
- 仓库内没有独立启动测试 runner；完整 QEMU 验证通过 `kt-demo` 进行。

## 许可

MIT，见 [LICENSE](LICENSE)。
