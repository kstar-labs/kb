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
  `build/single-header/kb.h`，并复制 `linker/kb_boot.ld` 作为链接器片段。
  kpm 最终发布 `include/kb.h` 和 `linker/kb_boot.ld` 两个 artifact。
- **地址模型**：x86_64 支持物理加载地址 `KB_LOAD_BASE` 与虚拟偏移
  `KB_VMA_OFFSET` 分离。identity（offset=0）和 high-half 都支持；高地址模式
  下启动代码在分页前只使用 linker fragment 提供的 `__kb_pa_*` 物理别名，
  分页后切换到链接 VMA。`kt-demo` 的低地址 target 和高地址 smoke target
  分别覆盖两种模式。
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

本仓库是正常模块化源码；单头和 linker fragment 在发布包装时生成，不把
生成后的 `include/kb.h` 当作源文件。kpm 的 `[generate]` 阶段运行
`make single-header`，产物映射为 vendor 里的
`kb/include/kb.h` 和 `kb/linker/kb_boot.ld`。完整设计、地址模型、边界、
boot info ABI、平台限制和下一步见
[docs/architecture.md](docs/architecture.md)。

## 目录

```text
include/kb/         公共头：API、boot info、debug 接口、x86_64 资源声明
arch/x86_64/        entry.S/AP trampoline、boot/ap/debug/power C 实现、内部头
tools/amalgamate.py 把模块化源码生成单头发布文件
linker/kb_boot.ld   x86_64 boot linker fragment 源文件
docs/architecture.md
kpackage.toml       kpm 包：generator + artifact；依赖 ktypes
Makefile            模块编译检查 + single-header 生成/检查
```

唯一外部依赖是 `ktypes`。

## 编译检查

本仓库目前还不是独立的可启动 image：它需要 payload 和链接脚本一起链接。
源码可以分别按模块编译；发布文件由 generator 生成：

```sh
# 并排仓库布局：../ktypes/include
make check                    # 模块编译 + 生成发布文件并编译单头
make single-header            # 生成 build/single-header/{kb.h,kb_boot.ld}

# 显式指定 ktypes 和编译期配置
make check KB_CONFIG_DEBUG=1 KB_CONFIG_CPU_COUNT=4 \
  KTYPES_INCLUDE=/path/to/ktypes/include
```

`make clean` 清除 `build/`。`make check` 先编译 `include/kb/` + `arch/x86_64/`
各模块，再生成并编译单头。完整启动验证在 kt-demo 中进行。`kt-demo` 的 target
descriptor 提供 `KB_CONFIG_CPU_COUNT`（来自 `SMP`）和 `KB_CONFIG_DEBUG`，并在
Makefile 中把这些配置追加为编译宏。

## 接入约定

对最终消费者来说，kpm 包 `kb` 发布两个 artifact：
`include/kb.h` 和 `linker/kb_boot.ld`。消费者需要：

1. 通过 kpm 使用包（当前 support 为 `x86_64/qemu-q35/multiboot1`）；
   kpm 会把 `.ld` artifact 所在目录放进一个自动生成的 link prelude，payload
   的 link script 可以直接写 `INCLUDE "kb_boot.ld"`；
2. 在恰好一个 C 翻译单元定义 `KB_IMPLEMENTATION` 并 include `kb.h`，其它翻译
   单元只 include `kb.h`；
3. 通过 target config/链接器符号提供 `KB_LOAD_BASE` 和 `KB_VMA_OFFSET`；
   payload link script 设置
   `. = KB_LOAD_BASE + KB_VMA_OFFSET; _skernel = .;`，然后
   `INCLUDE "kb_boot.ld"`，并定义 `_edata`、`_ebss`、`__bss_start`、
   `__bss_end`。高地址构建时，payload 自己的输出段必须使用
   `AT(ADDR(section) - KB_VMA_OFFSET)`；
4. 定义 `void kb_payload_entry(const struct kb_boot_info *info)`；
5. 提供 `ktypes.h` 的 include 路径，并按目标传入 `KB_CONFIG_*` 和匹配 VMA
   的 x86_64 code model（identity 常用 `-mcmodel=small`，
   `0xffff800000000000` 一类高地址常用 `-mcmodel=large`）；
6. 若直接 `make` 而不经 kpm，payload 自己的构建需要生成等价的
   `SEARCH_DIR` 或 `-T <prelude>` 前导脚本，让 ld 找到 `kb_boot.ld`。

`kb_boot.ld` 提供物理别名和地址约束断言，例如 `__kb_pa_boot_pml4`、
`__kb_vma_offset`、`__kb_high_pml4_index`。kb 的 Multiboot header 使用这些
物理别名；`_skernel`、`_start`、`GDT/PML4/stack` 符号则是链接 VMA。高地址
构建时不能把 `_skernel` 直接当作物理地址。

x86_64 当前额外导出初始 GDT、PML4 和 bootstrap stack：

```c
extern uint64_t kb_x86_64_boot_gdt[8];
extern uint64_t kb_x86_64_boot_pml4[512];
extern uint8_t kb_x86_64_boot_stack_bottom[];
extern uint8_t kb_x86_64_boot_stack_top[];
```

这些符号在 payload 的链接地址空间中解析；高地址构建时它们是 VMA，不能直接
写入 CR3/GDTR。这些是过渡性的架构资源；payload 的 TSS 和用户页表可以使用
它们，完整所有权模型在后续版本中收敛。

高地址模式下，`struct kb_boot_info` 本身及其指针字段都是 handoff 后的 VMA；
`memory_regions` 数组里的 base/size 仍表示物理地址/长度。kb 会把 Multiboot
的 cmdline、loader name 和 firmware data 指针转换成对应的高地址别名。

## 已知限制

- x86_64 平台 profile 固定为 `qemu-q35`，CPU 数量来自编译期
  `KB_CONFIG_CPU_COUNT`，APIC ID 按连续编号假设；
- 初始页表覆盖物理 0..1 GiB；高地址模式额外建立
  `[KB_VMA_OFFSET, KB_VMA_OFFSET + 1 GiB)` 的直接映射。`KB_VMA_OFFSET`
  必须 2 MiB 对齐，且 1 GiB 映射窗口不能跨越 512 GiB 的 PML4 边界；镜像
  和 BSS 必须落在物理 1 GiB 内；
- 高地址模式是固定链接地址的模型，不支持 KASLR 或运行期重定位；payload
  必须使用与链接 VMA 匹配的 code model；
- xAPIC MMIO、BSP LAPIC 已初始化是 `kb_cpu_start()` 的前置条件；
- 复位/关机只针对 QEMU q35；
- 尚未实现 AArch64、RISC-V、VHE、ACPI 或 FDT 解析；
- 仓库内没有独立启动测试 runner；完整 QEMU 验证通过 `kt-demo` 进行。

## 许可

MIT，见 [LICENSE](LICENSE)。
