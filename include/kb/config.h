#ifndef KB_CONFIG_H
#define KB_CONFIG_H

/*
 * kb 编译期配置。
 *
 * 宿主/构建系统可以在包含 kb 头文件前用 -D 覆盖这些宏；默认值适合
 * QEMU x86_64 / AArch64 / RISC-V 64 原型。生产构建建议关闭早期调试输出。
 *
 * KB_CONFIG_DEBUG=1 时，x86_64 入口会先在 32 位阶段和进入长模式后向
 * COM1 各输出一个原始心跳字符（K / L），随后才由 C 代码输出可读的
 * boot info 摘要；AArch64 使用 QEMU virt 的 PL011，RISC-V 使用 QEMU
 * virt 的 NS16550 输出摘要。心跳/摘要用于定位“连 C 都还没到”的启动问题。
 */

#ifndef KB_CONFIG_DEBUG
#define KB_CONFIG_DEBUG 0
#endif

#ifndef KB_CONFIG_CPU_COUNT
#define KB_CONFIG_CPU_COUNT 1U
#endif

#if KB_CONFIG_CPU_COUNT < 1
#error "KB_CONFIG_CPU_COUNT must be at least 1"
#endif

/*
 * 平台选择。
 *
 * kb 采用 platform-first 结构：板级/SoC 的早期资源（内存窗口、CPU 列表、
 * 调试串口、PSCI/GIC 策略等）放在 platform/<name>/ 中，架构通用实现放在
 * arch/<arch>/ 中。运行时不解析 DTS；DTS 由开发者/工具阅读后填写到平台
 * profile。未显式指定时按架构选择默认的 QEMU 平台。
 */
#define KB_PLATFORM_AUTO             0U
#define KB_PLATFORM_QEMU_Q35_X86_64  1U
#define KB_PLATFORM_QEMU_VIRT_AARCH64 2U
#define KB_PLATFORM_RK3588_AARCH64   3U
#define KB_PLATFORM_QEMU_VIRT_RISCV64 4U

#ifndef KB_CONFIG_PLATFORM
#define KB_CONFIG_PLATFORM KB_PLATFORM_AUTO
#endif

#if KB_CONFIG_PLATFORM == KB_PLATFORM_AUTO
#if defined(__aarch64__)
#undef KB_CONFIG_PLATFORM
#define KB_CONFIG_PLATFORM KB_PLATFORM_QEMU_VIRT_AARCH64
#elif defined(__riscv) && __riscv_xlen == 64
#undef KB_CONFIG_PLATFORM
#define KB_CONFIG_PLATFORM KB_PLATFORM_QEMU_VIRT_RISCV64
#elif defined(__x86_64__)
#undef KB_CONFIG_PLATFORM
#define KB_CONFIG_PLATFORM KB_PLATFORM_QEMU_Q35_X86_64
#endif
#endif

/*
 * 平台 profile 使用的默认单一 RAM 区域；平台文件可覆盖或提供多段映射。
 * QEMU AArch64 默认 0x40000000 + 256 MiB；QEMU RV64 默认 0x80000000 +
 * 256 MiB。
 */
#ifndef KB_CONFIG_PLATFORM_RAM_BASE
#if defined(__riscv) && __riscv_xlen == 64
#define KB_CONFIG_PLATFORM_RAM_BASE 0x80000000ULL
#else
#define KB_CONFIG_PLATFORM_RAM_BASE 0x40000000ULL
#endif
#endif

#ifndef KB_CONFIG_PLATFORM_RAM_SIZE
#define KB_CONFIG_PLATFORM_RAM_SIZE 0x10000000ULL
#endif

#ifndef KB_CONFIG_MAX_MEMORY_REGIONS
#define KB_CONFIG_MAX_MEMORY_REGIONS 32U
#endif

/*
 * RISC-V 64 配置。
 *
 * KB_CONFIG_RISCV64_MAX_CPUS: RV64 侧 CPU/栈数组容量；默认沿用
 * KB_CONFIG_CPU_COUNT。
 *
 * KB_CONFIG_RISCV64_DEBUG_UART_BASE: QEMU virt NS16550A 物理基址。
 */
#ifndef KB_CONFIG_RISCV64_MAX_CPUS
#define KB_CONFIG_RISCV64_MAX_CPUS KB_CONFIG_CPU_COUNT
#endif

#if KB_CONFIG_RISCV64_MAX_CPUS < 1
#error "KB_CONFIG_RISCV64_MAX_CPUS must be at least 1"
#endif

#ifndef KB_CONFIG_RISCV64_DEBUG_UART_BASE
#define KB_CONFIG_RISCV64_DEBUG_UART_BASE 0x10000000ULL
#endif

/*
 * AArch64 配置。
 *
 * KB_CONFIG_AARCH64_VHE: 从 EL2 启动且硬件支持 VHE 时是否保持 EL2
 * 并使用 VHE。默认关闭，让按 EL1 编写的 payload 保持原有行为。
 *
 * KB_CONFIG_AARCH64_EL2_PSCI_PROXY: 从 EL2 下降到 EL1 时是否安装
 * EL2 的 SMC trap/PSCI proxy。默认打开；关闭后 EL2->EL1 模式的 PSCI
 * 不可用，kb 会把 psci_method 标记为 NONE，避免在 EL1 直接发 SMC。
 *
 * KB_CONFIG_AARCH64_DEBUG_UART_BASE: QEMU virt PL011 物理基址。
 *
 * KB_CONFIG_AARCH64_GICV3: 从 EL2 启动时是否设置 ICC_SRE_EL2.Enable，
 * 以便后续 payload 在 EL1 访问 GICv3 system register。默认关闭，避免
 * 在只有 GICv2 的平台上访问不存在的 system register。
 *
 * KB_CONFIG_AARCH64_MAX_CPUS: AArch64 侧 CPU/栈数组容量；默认沿用
 * KB_CONFIG_CPU_COUNT。FDT 报告的 CPU 数量超过容量时会被截断。
 */
#ifndef KB_CONFIG_AARCH64_VHE
#define KB_CONFIG_AARCH64_VHE 0
#endif

#ifndef KB_CONFIG_AARCH64_EL2_PSCI_PROXY
#define KB_CONFIG_AARCH64_EL2_PSCI_PROXY 1
#endif

#ifndef KB_CONFIG_AARCH64_DEBUG_UART_BASE
#define KB_CONFIG_AARCH64_DEBUG_UART_BASE 0x09000000ULL
#endif

#ifndef KB_CONFIG_AARCH64_GICV3
#define KB_CONFIG_AARCH64_GICV3 0
#endif

#ifndef KB_CONFIG_AARCH64_MAX_CPUS
#define KB_CONFIG_AARCH64_MAX_CPUS KB_CONFIG_CPU_COUNT
#endif

#if KB_CONFIG_AARCH64_MAX_CPUS < 1
#error "KB_CONFIG_AARCH64_MAX_CPUS must be at least 1"
#endif

#endif /* KB_CONFIG_H */
