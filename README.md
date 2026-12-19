# kboot-lab

`kb` 是 k* 内核库生态中的早期启动库：位于固件/QEMU loader 之后、payload 内核
之前，负责最早期入口、统一 boot info、早期调试、CPU bring-up 和关机/复位。

## 1. k* 库与 kpm

k* 是一组面向裸机内核的独立库，公共基础类型来自 `ktypes`：

| 库 | 作用 |
|---|---|
| `ktypes` | 固定宽度整数、地址类型、属性宏和基础工具宏，不依赖 libc |
| `kb` | 本仓库；早期入口、boot info、debug、AP 启动、关机/复位 |
| `km` | 物理页分配、buddy/slab、页表/vmalloc、页缓存 |
| `kt` | 任务、调度器、锁、时间运行时 |
| `ks` | Linux syscall ABI 分发、用户指针检查、host port 边界 |

`kpm` 是 k* 的工作区/包管理器和轻量构建驱动：

- `kpackage.toml` 描述包版本、生成器、artifact、支持平台和依赖；
- `kpm.toml` 描述 workspace 和 target；`kpm.lock` 固定源码 commit、版本、产物哈希；
- `kpm sync` 生成并校验 `.kpm/vendor`；`kpm build` 编译；`kpm run` 运行；
- kb 发布 `include/kb.h` 单头和三个 linker fragment：
  `kb_boot.ld`、`kb_boot_aarch64.ld`、`kb_boot_riscv64.ld`。

唯一外部依赖是 `ktypes`。单头由 [tools/amalgamate.py](tools/amalgamate.py) 生成，
同时包含 x86_64、AArch64、RISC-V 64 三个后端。

## 2. 支持的平台

| 架构 | 平台 | 启动协议 | 状态 | Smoke |
|---|---|---|---|---|
| x86_64 | `qemu-q35` | Multiboot1 | 已实现 | `make smoke-x86_64` |
| AArch64 | `qemu-virt` | raw ARM64 Image | 已实现 | `make smoke-aarch64` |
| RISC-V 64 | `qemu-virt` | OpenSBI/SBI raw binary | 已实现 | `make smoke-riscv64` |

设计原则：

- **platform-first**：板级/SoC 资源放 `platform/<name>-<arch>/platform.c`，架构
  通用实现放 `arch/<arch>/`；
- **运行时不解析 DTS**：开发者或工具阅读 DTS 后填写 platform profile；firmware
  传入的 DTB 只作为原始指针透传（`fdt_size` 为 0）；
- 支持 `KB_LOAD_BASE` / `KB_VMA_OFFSET` 分离，low/high VMA 都可构建。

已实现的主要能力：

- x86_64：Multiboot1、COM1、xAPIC INIT/SIPI AP、QEMU q35 关机/复位；
- AArch64：EL1/EL2、VHE 可选、EL2 PSCI proxy、FDT 透传、PSCI CPU_ON/SYSTEM_OFF/SYSTEM_RESET、PL011；
- RISC-V 64：OpenSBI S-mode、Sv39、SBI HSM/SRST、NS16550A。

详细说明：

- [docs/x86_64.md](docs/x86_64.md)
- [docs/aarch64.md](docs/aarch64.md)
- [docs/riscv64.md](docs/riscv64.md)
- [docs/architecture.md](docs/architecture.md)

## 3. API

公共 API 在 [include/kb/kb.h](include/kb/kb.h)、
[include/kb/debug.h](include/kb/debug.h) 和各架构头中。

### 启动交接

```c
void kb_payload_entry(const struct kb_boot_info *info);
```

payload 必须实现；kb 构造完 boot info 后调用。

### 运行控制

```c
enum kb_status kb_cpu_start(uint32_t cpu_id, uintptr_t stack_top,
                            kb_cpu_entry_fn entry, void *arg);
NORETURN void kb_system_poweroff(void);
NORETURN void kb_system_reset(void);
```

- `kb_cpu_start()`：启动一个 AP，返回只表示启动请求已发出；
- AArch64 走 PSCI `CPU_ON`，RISC-V 走 SBI HSM `hart_start`，x86_64 要求 BSP
  已使能本地 APIC；
- 关机/复位：x86_64 使用 QEMU q35 端口，AArch64 使用 PSCI，RISC-V 使用 SBI SRST。

### 早期调试

```c
void kb_debug_putc(char c);
void kb_debug_puts(const char *s);
void kb_debug_hex64(uint64_t value);
```

由 `KB_CONFIG_DEBUG` 控制；关闭时为空操作。

### Boot info

```c
struct kb_boot_info {
    uint32_t magic, version, size;
    uint64_t features;
    uint32_t arch, boot_protocol, virt_mode;
    uint32_t boot_cpu_id, cpu_count, memory_region_count;
    const char *platform_name, *bootloader_name, *cmdline;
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

关键类型和枚举：

- `kb_memory_region`：`base`/`size` 是物理地址/长度，`type` 是 `KB_MEMORY_*`；
- `kb_cpu_info`：逻辑 CPU 编号、flags、硬件 ID（APIC ID / MPIDR / hartid）；
- `KB_ARCH_*`、`KB_BOOT_PROTOCOL_*`、`KB_VIRT_*`、`KB_FEATURE_*`、`KB_STATUS_*`；
- `arch_state` 类型：
  - x86_64：[include/kb/x86_64.h](include/kb/x86_64.h)；
  - AArch64：[include/kb/aarch64.h](include/kb/aarch64.h)；
  - RISC-V 64：[include/kb/riscv64.h](include/kb/riscv64.h)。

### 编译期配置

配置在 [include/kb/config.h](include/kb/config.h)：

- 通用：`KB_CONFIG_DEBUG`、`KB_CONFIG_CPU_COUNT`、`KB_CONFIG_MAX_MEMORY_REGIONS`；
- 平台：`KB_CONFIG_PLATFORM`（默认按架构选 QEMU 平台）；
- AArch64：`KB_CONFIG_AARCH64_VHE`、`EL2_PSCI_PROXY`、`GICV3`、`DEBUG_UART_BASE`；
- RISC-V：`KB_CONFIG_RISCV64_MAX_CPUS`、`KB_CONFIG_RISCV64_DEBUG_UART_BASE`；
- 链接器侧：`KB_LOAD_BASE`、`KB_VMA_OFFSET`、`KB_PHYS_MAP_BASE/END`。

当前没有公开的 PSCI/SBI/MMU/GIC/FDT 解析 API；这些由 kb 内部或 payload 自己处理。

## 4. 添加新平台与运行测试

### 添加平台 profile

同架构新增平台时，优先只增加 `platform/<name>-<arch>/platform.c`：

1. 填写 `struct kb_platform_desc`：
   - `name`、`cpu_count`、`cpu_hw_base/stride`；
   - `normal_regions` / `device_regions`（初始 MMU 物理窗口）；
   - `memory_regions`（boot info 的 usable/reserved map）；
   - `console_kind/base/reg_shift`；
   - `psci_policy`、`power_kind`、`flags`。
2. 在 [include/kb/config.h](include/kb/config.h) 增加平台 ID，并设置默认选择；
3. 更新 [Makefile](Makefile) 和 [tools/amalgamate.py](tools/amalgamate.py) 的平台/
   架构源文件列表；
4. 若新平台需要非 QEMU 物理布局，target 传入正确的
   `KB_LOAD_BASE`、`KB_VMA_OFFSET`、`KB_PHYS_MAP_BASE/END`；
5. 在 [kpackage.toml](kpackage.toml) 的 `[support]` 增加平台/启动协议；
6. 增加 `tests/<platform>-smoke/` 和对应的 `smoke-*` Makefile target。

如果新增的是全新架构，还需要增加：

- `arch/<arch>/` 入口、MMU、CPU 启动、debug、power；
- `include/kb/<arch>.h`；
- `linker/kb_boot_<arch>.ld`；
- `tools/amalgamate.py` 的架构条件与源码列表；
- `Makefile` 的工具链变量、CFLAGS、模块/单头检查。

原则：平台目录只放静态资源和平台策略，不放架构入口/页表实现；架构无关逻辑
不要复制到各平台。

### 运行测试

依赖：C 编译器、`make`、Python 3；跨架构检查需要
`aarch64-linux-gnu-gcc`；RISC-V 64 会自动选择
`riscv64-linux-gnu-gcc` 或 `riscv64-linux-musl-gcc`。

```sh
# 三个架构的模块编译 + 单头生成/编译
make check

# 只检查某个架构
make check ARCH=x86_64
make check ARCH=aarch64
make check ARCH=riscv64

# 打开早期调试输出再检查
make check KB_CONFIG_DEBUG=1

# 生成发布用单头和 linker fragment
make single-header

# QEMU 端到端 smoke
make smoke-x86_64
make smoke-aarch64
make smoke-riscv64
```

smoke 测试分别验证 low/high VMA、非 1 GiB 对齐的 high VMA offset、SMP AP
启动和关机/复位；测试脚本检查串口中的 `TEST: PASS` 和 QEMU 退出状态。

许可证：MIT，见 [LICENSE](LICENSE)。
