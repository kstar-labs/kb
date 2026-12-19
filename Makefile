# kboot-lab：模块化源码检查 + 发布用单头生成。
# 完整启动链接/运行由消费方（以及 tests/ 下的 QEMU smoke payload）验证。
# ARCH 可选 all（默认）、x86_64、aarch64；单头始终同时包含两个后端。
.DEFAULT_GOAL := check

ARCH ?= all
CC ?= gcc
AARCH64_CC ?= aarch64-linux-gnu-gcc
QEMU ?= qemu-system-aarch64
PYTHON ?= python3
BUILD_DIR ?= build
KTYPES_INCLUDE ?= ../ktypes/include
KB_CONFIG_DEBUG ?= 0
KB_CONFIG_CPU_COUNT ?= 4

ifeq ($(ARCH),all)
KB_ARCHES := x86_64 aarch64
else ifeq ($(ARCH),x86_64)
KB_ARCHES := x86_64
else ifeq ($(ARCH),aarch64)
KB_ARCHES := aarch64
else
$(error ARCH must be all, x86_64 or aarch64)
endif

# CFLAGS 是用户可覆盖的公共基础选项；架构相关选项分别追加。
CFLAGS ?= -std=gnu11 -O2 -g
COMMON_CFLAGS := $(CFLAGS)
COMMON_CFLAGS += -Wall -Wextra -Werror -ffreestanding -fno-builtin
COMMON_CFLAGS += -fno-tree-loop-distribute-patterns
COMMON_CFLAGS += -fno-stack-protector -fno-stack-clash-protection -fno-common
COMMON_CFLAGS += -fno-pic -fno-pie
COMMON_CFLAGS += -fno-asynchronous-unwind-tables -fno-unwind-tables
COMMON_CFLAGS += -nostdinc -Iinclude -I$(KTYPES_INCLUDE)
COMMON_CFLAGS += -DKB_CONFIG_DEBUG=$(KB_CONFIG_DEBUG)
COMMON_CFLAGS += -DKB_CONFIG_CPU_COUNT=$(KB_CONFIG_CPU_COUNT)
COMMON_CFLAGS += -MMD -MP

X86_64_CFLAGS := $(COMMON_CFLAGS)
X86_64_CFLAGS += -mcmodel=small -mno-red-zone
X86_64_CFLAGS += -mno-mmx -mno-sse -mno-sse2 -mno-80387

AARCH64_CFLAGS := $(COMMON_CFLAGS)
AARCH64_CFLAGS += -mgeneral-regs-only -march=armv8-a
AARCH64_CFLAGS += -mno-outline-atomics -ffixed-x18

KB_PUBLIC_HEADERS := \
	include/kb/config.h \
	include/kb/kb.h \
	include/kb/debug.h \
	include/kb/x86_64.h \
	include/kb/aarch64.h
X86_64_INTERNAL_HEADERS := \
	arch/x86_64/io.h \
	arch/x86_64/multiboot.h \
	arch/x86_64/internal.h
AARCH64_INTERNAL_HEADERS := \
	arch/aarch64/internal.h
PLATFORM_HEADERS := platform/common/platform.h
ALL_HEADERS := $(KB_PUBLIC_HEADERS) $(X86_64_INTERNAL_HEADERS) \
	$(AARCH64_INTERNAL_HEADERS) $(PLATFORM_HEADERS)

X86_64_C := \
	arch/x86_64/debug.c \
	arch/x86_64/boot.c \
	arch/x86_64/ap.c \
	arch/x86_64/power.c \
	platform/qemu-q35-x86_64/platform.c
X86_64_ASM := \
	arch/x86_64/entry.S \
	arch/x86_64/ap_trampoline.S
AARCH64_C := \
	platform/qemu-virt-aarch64/platform.c \
	arch/aarch64/debug.c \
	arch/aarch64/boot.c \
	arch/aarch64/mmu.c \
	arch/aarch64/psci.c \
	arch/aarch64/ap.c \
	arch/aarch64/power.c
AARCH64_ASM := \
	arch/aarch64/entry.S \
	arch/aarch64/vectors.S

X86_64_OBJS := $(patsubst %.c,$(BUILD_DIR)/obj/%.c.o,$(X86_64_C)) \
	$(patsubst %.S,$(BUILD_DIR)/obj/%.S.o,$(X86_64_ASM))
AARCH64_OBJS := $(patsubst %.c,$(BUILD_DIR)/obj/%.c.o,$(AARCH64_C)) \
	$(patsubst %.S,$(BUILD_DIR)/obj/%.S.o,$(AARCH64_ASM))
DEPS := $(patsubst %.o,%.d,$(X86_64_OBJS) $(AARCH64_OBJS))

SINGLE_HEADER := $(BUILD_DIR)/single-header/kb.h
SINGLE_LINKER_FRAGMENT := $(BUILD_DIR)/single-header/kb_boot.ld
SINGLE_AARCH64_LINKER_FRAGMENT := $(BUILD_DIR)/single-header/kb_boot_aarch64.ld

X86_64_CONFIG_STAMP := $(BUILD_DIR)/config.x86_64.stamp
AARCH64_CONFIG_STAMP := $(BUILD_DIR)/config.aarch64.stamp

$(X86_64_CONFIG_STAMP): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(CC)' '$(X86_64_CFLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(AARCH64_CONFIG_STAMP): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(AARCH64_CC)' '$(AARCH64_CFLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(X86_64_OBJS): $(ALL_HEADERS)
$(AARCH64_OBJS): $(ALL_HEADERS)

$(BUILD_DIR)/obj/arch/x86_64/%.c.o: arch/x86_64/%.c $(X86_64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(X86_64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/arch/x86_64/%.S.o: arch/x86_64/%.S $(X86_64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(X86_64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/arch/aarch64/%.c.o: arch/aarch64/%.c $(AARCH64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(AARCH64_CC) $(AARCH64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/arch/aarch64/%.S.o: arch/aarch64/%.S $(AARCH64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(AARCH64_CC) $(AARCH64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/platform/qemu-q35-x86_64/%.c.o: platform/qemu-q35-x86_64/%.c $(X86_64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(X86_64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/platform/qemu-virt-aarch64/%.c.o: platform/qemu-virt-aarch64/%.c $(AARCH64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(AARCH64_CC) $(AARCH64_CFLAGS) -c $< -o $@

.PHONY: all single-header check check-modules check-single-header \
	check-modules-x86_64 check-modules-aarch64 \
	check-single-header-x86_64 check-single-header-aarch64 \
	smoke-aarch64 clean FORCE

all: check

# 发布生成器必须每次运行；不依赖 build 目录中的旧产物。
single-header:
	@mkdir -p $(dir $(SINGLE_HEADER))
	$(PYTHON) tools/amalgamate.py --output $(SINGLE_HEADER)
	@cp linker/kb_boot.ld $(SINGLE_LINKER_FRAGMENT)
	@cp linker/kb_boot_aarch64.ld $(SINGLE_AARCH64_LINKER_FRAGMENT)

check-modules-x86_64: $(X86_64_OBJS)
	@echo "kb x86_64 modular compile check: OK"

check-modules-aarch64: $(AARCH64_OBJS)
	@echo "kb aarch64 modular compile check: OK"

MODULE_CHECKS :=
ifneq (,$(filter x86_64,$(KB_ARCHES)))
MODULE_CHECKS += check-modules-x86_64
endif
ifneq (,$(filter aarch64,$(KB_ARCHES)))
MODULE_CHECKS += check-modules-aarch64
endif

check-modules: $(MODULE_CHECKS)

check-single-header-x86_64: single-header $(X86_64_CONFIG_STAMP)
	@mkdir -p $(dir $(BUILD_DIR)/obj/kb_single_header.o)
	$(CC) $(X86_64_CFLAGS) -DKB_IMPLEMENTATION -x c -c $(SINGLE_HEADER) -o $(BUILD_DIR)/obj/kb_single_header.x86_64.o
	@echo "kb x86_64 single-header compile check: OK"

check-single-header-aarch64: single-header $(AARCH64_CONFIG_STAMP)
	@mkdir -p $(dir $(BUILD_DIR)/obj/kb_single_header.o)
	$(AARCH64_CC) $(AARCH64_CFLAGS) -DKB_IMPLEMENTATION -x c -c $(SINGLE_HEADER) -o $(BUILD_DIR)/obj/kb_single_header.aarch64.o
	@echo "kb aarch64 single-header compile check: OK"

SINGLE_HEADER_CHECKS :=
ifneq (,$(filter x86_64,$(KB_ARCHES)))
SINGLE_HEADER_CHECKS += check-single-header-x86_64
endif
ifneq (,$(filter aarch64,$(KB_ARCHES)))
SINGLE_HEADER_CHECKS += check-single-header-aarch64
endif

check-single-header: $(SINGLE_HEADER_CHECKS)

check: check-modules check-single-header

# 可选的 QEMU AArch64 端到端 smoke 测试（需要 qemu-system-aarch64）。
smoke-aarch64: single-header
	@AARCH64_CC="$(AARCH64_CC)" BUILD_DIR="$(BUILD_DIR)" \
		KTYPES_INCLUDE="$(KTYPES_INCLUDE)" QEMU="$(QEMU)" \
		sh tests/aarch64-smoke/run.sh

FORCE:

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
