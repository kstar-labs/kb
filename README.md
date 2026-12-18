# kboot-lab

`kboot-lab` 是早期启动库 `kb` 的独立仓库。`kb` 位于固件/U-Boot/OpenSBI/QEMU
loader 之后、payload 内核之前，负责最早期入口、统一 boot info、编译期可选
的串口调试、CPU bring-up 和系统复位/关机。

`kb` **不是 bootloader**：它不加载镜像，不实现存储、网络或文件系统，也不替代
U-Boot/OpenSBI。当前阶段只实现 QEMU x86_64；QEMU AArch64 和 RISC-V 64 是后续
目标，真实板卡和 VHE 暂未实现或验证。

## 当前状态

- **打包形态**：单头 `include/kb.h`。它同时包含公共 API、C 实现和 x86_64
  启动内联汇编，是 kpm 包 `kb` 的唯一 artifact；不再发布或编译独立的 `.S`。
- **QEMU q35 x86_64 / Multiboot1**：已实现。原型先在 `kt-demo` 中开发并运行，
  在 1/4/8 CPU 下通过启动回归；现在 `kt-demo` 通过 kpm 直接消费本仓库。
- **早期调试**：编译期开关 `KB_CONFIG_DEBUG`，x86_64 直接在 COM1 输出原始
  心跳和 boot info 摘要。
- **多核**：`kb_cpu_start()` 通过 xAPIC INIT/SIPI 启动 AP。
- **关机/复位**：`kb_system_poweroff()` / `kb_system_reset()`，当前使用
  QEMU q35 端口。
- **平台信息**：当前由 Multiboot memory map 和编译期 QEMU profile 组成；
  FDT/ACPI 字段已预留，尚未实现解析。
- **QEMU AArch64 / RISC-V 64**：尚未实现。
- **AArch64 VHE**：可选设计目标，尚未实现。

完整设计、边界、boot info ABI、平台限制和下一步见
[docs/architecture.md](docs/architecture.md)。

## 目录

```text
include/kb.h         # 公共 API + C 实现 + x86_64 启动内联汇编
kpackage.toml        # kpm 包：一个 artifact include/kb.h，依赖 ktypes
docs/architecture.md
Makefile             # 单头 freestanding 编译检查
README.md
```

唯一外部依赖是 `ktypes`。构建系统在 include 路径中提供 `ktypes.h`，并按目标
传入 `KB_CONFIG_*` 编译宏。

## 编译检查

本仓库目前不是独立的可启动 image：它需要 payload 的链接脚本一起链接。单头
可以通过下面的命令做 freestanding 编译检查：

```sh
# 并排仓库布局：../ktypes/include
make check

# 显式指定 ktypes 和编译期配置
make check KB_CONFIG_DEBUG=1 KB_CONFIG_CPU_COUNT=4 \
  KTYPES_INCLUDE=/path/to/ktypes/include
```

`make clean` 清除 `build/`；`make check` 把 `include/kb.h` 作为 C 源文件并定义
`KB_IMPLEMENTATION` 编译。完整启动验证在 `kt-demo` 中进行。`kt-demo` 的 target
descriptor 提供 `KB_CONFIG_CPU_COUNT`（来自 `SMP`）和 `KB_CONFIG_DEBUG`，并在
Makefile 中把这些配置追加为编译宏。

## 接入约定

1. 通过 kpm 使用包 `kb`（当前 `[support]` 为 `x86_64/qemu-q35/multiboot1`），
   或把 `include/kb.h` 放入 include 路径。
2. 恰好一个 C 翻译单元定义 `KB_IMPLEMENTATION` 后 include：

   ```c
   #define KB_IMPLEMENTATION
   #include "kb.h"
   ```

   它会生成本头中的 C 实现和 x86_64 启动内联汇编段。
3. 其它内核代码只 include `"kb.h"`，取得公共 API 和类型。
4. payload 的 linker script 仍需把 boot 入口放在映像开头，并定义 Multiboot
   头使用的 `_skernel`、`_edata`、`_ebss` 以及 BSS 边界符号；kb 不再发布
   linker 文件。当前 x86_64 需要的段名是 `.text.boot`、`.data.boot` 和
   `.text.ap_tramp`。
5. 定义 `void kb_payload_entry(const struct kb_boot_info *info)`。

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
