#ifndef KB_CONFIG_H
#define KB_CONFIG_H

/*
 * kb 编译期配置。
 *
 * 宿主/构建系统可以在包含 kb 头文件前用 -D 覆盖这些宏；默认值适合
 * 最初的 QEMU x86_64 原型。生产构建建议关闭早期调试输出。
 *
 * KB_CONFIG_DEBUG=1 时，x86_64 入口会先在 32 位阶段和进入长模式后向
 * COM1 各输出一个原始心跳字符（K / L），随后才由 C 代码输出可读的
 * boot info 摘要。心跳用于定位“连 C 都还没到”的启动问题。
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

#ifndef KB_CONFIG_MAX_MEMORY_REGIONS
#define KB_CONFIG_MAX_MEMORY_REGIONS 32U
#endif

#endif /* KB_CONFIG_H */
