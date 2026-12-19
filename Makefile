# kboot-lab：模块化源码检查 + 发布用单头生成。
# 完整启动链接/运行由消费方（以及 tests/ 下的 QEMU smoke payload）验证。
# ARCH 可选 all（默认）、x86_64、aarch64、riscv64；单头包含三个后端。
.DEFAULT_GOAL := check

ARCH ?= all
CC ?= gcc
AARCH64_CC ?= aarch64-linux-gnu-gcc
RISCV64_CC ?= $(shell command -v riscv64-linux-gnu-gcc 2>/dev/null || command -v riscv64-linux-musl-gcc 2>/dev/null || echo riscv64-linux-gnu-gcc)
RISCV64_OBJCOPY ?= $(shell command -v riscv64-linux-gnu-objcopy 2>/dev/null || command -v riscv64-linux-musl-objcopy 2>/dev/null || echo riscv64-linux-gnu-objcopy)
QEMU ?= qemu-system-aarch64
QEMU_RISCV64 ?= qemu-system-riscv64
QEMU_X86_64 ?= qemu-system-x86_64
PYTHON ?= python3
BUILD_DIR ?= build
KTYPES_INCLUDE ?= ../ktypes/include
KB_CONFIG_DEBUG ?= 0
KB_CONFIG_CPU_COUNT ?= 4

ifeq ($(ARCH),all)
KB_ARCHES := x86_64 aarch64 riscv64
else ifeq ($(ARCH),x86_64)
KB_ARCHES := x86_64
else ifeq ($(ARCH),aarch64)
KB_ARCHES := aarch64
else ifeq ($(ARCH),riscv64)
KB_ARCHES := riscv64
else
$(error ARCH must be all, x86_64, aarch64 or riscv64)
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

RISCV64_CFLAGS := $(COMMON_CFLAGS)
RISCV64_CFLAGS += -march=rv64imac -mabi=lp64 -mcmodel=medany
RISCV64_CFLAGS += -mno-relax -msmall-data-limit=0

KB_PUBLIC_HEADERS := \
	include/kb/config.h \
	include/kb/kb.h \
	include/kb/debug.h \
	include/kb/x86_64.h \
	include/kb/aarch64.h \
	include/kb/riscv64.h
X86_64_INTERNAL_HEADERS := \
	arch/x86_64/io.h \
	arch/x86_64/multiboot.h \
	arch/x86_64/internal.h
AARCH64_INTERNAL_HEADERS := \
	arch/aarch64/internal.h
RISCV64_INTERNAL_HEADERS := \
	arch/riscv64/internal.h
PLATFORM_HEADERS := platform/common/platform.h platform/common/console.h
ALL_HEADERS := $(KB_PUBLIC_HEADERS) $(X86_64_INTERNAL_HEADERS) \
	$(AARCH64_INTERNAL_HEADERS) $(RISCV64_INTERNAL_HEADERS) $(PLATFORM_HEADERS)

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
RISCV64_C := \
	platform/qemu-virt-riscv64/platform.c \
	arch/riscv64/debug.c \
	arch/riscv64/boot.c \
	arch/riscv64/mmu.c \
	arch/riscv64/sbi.c \
	arch/riscv64/ap.c \
	arch/riscv64/power.c
RISCV64_ASM := \
	arch/riscv64/entry.S \
	arch/riscv64/trap.S

X86_64_OBJS := $(patsubst %.c,$(BUILD_DIR)/obj/%.c.o,$(X86_64_C)) \
	$(patsubst %.S,$(BUILD_DIR)/obj/%.S.o,$(X86_64_ASM))
AARCH64_OBJS := $(patsubst %.c,$(BUILD_DIR)/obj/%.c.o,$(AARCH64_C)) \
	$(patsubst %.S,$(BUILD_DIR)/obj/%.S.o,$(AARCH64_ASM))
RISCV64_OBJS := $(patsubst %.c,$(BUILD_DIR)/obj/%.c.o,$(RISCV64_C)) \
	$(patsubst %.S,$(BUILD_DIR)/obj/%.S.o,$(RISCV64_ASM))
DEPS := $(patsubst %.o,%.d,$(X86_64_OBJS) $(AARCH64_OBJS) $(RISCV64_OBJS))

SINGLE_HEADER := $(BUILD_DIR)/single-header/kb.h
SINGLE_LINKER_FRAGMENT := $(BUILD_DIR)/single-header/kb_boot.ld
SINGLE_AARCH64_LINKER_FRAGMENT := $(BUILD_DIR)/single-header/kb_boot_aarch64.ld
SINGLE_RISCV64_LINKER_FRAGMENT := $(BUILD_DIR)/single-header/kb_boot_riscv64.ld

X86_64_CONFIG_STAMP := $(BUILD_DIR)/config.x86_64.stamp
AARCH64_CONFIG_STAMP := $(BUILD_DIR)/config.aarch64.stamp
RISCV64_CONFIG_STAMP := $(BUILD_DIR)/config.riscv64.stamp

$(X86_64_CONFIG_STAMP): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(CC)' '$(X86_64_CFLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(AARCH64_CONFIG_STAMP): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(AARCH64_CC)' '$(AARCH64_CFLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(RISCV64_CONFIG_STAMP): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(RISCV64_CC)' '$(RISCV64_CFLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(X86_64_OBJS): $(ALL_HEADERS)
$(AARCH64_OBJS): $(ALL_HEADERS)
$(RISCV64_OBJS): $(ALL_HEADERS)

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

$(BUILD_DIR)/obj/arch/riscv64/%.c.o: arch/riscv64/%.c $(RISCV64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(RISCV64_CC) $(RISCV64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/arch/riscv64/%.S.o: arch/riscv64/%.S $(RISCV64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(RISCV64_CC) $(RISCV64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/platform/qemu-q35-x86_64/%.c.o: platform/qemu-q35-x86_64/%.c $(X86_64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(X86_64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/platform/qemu-virt-aarch64/%.c.o: platform/qemu-virt-aarch64/%.c $(AARCH64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(AARCH64_CC) $(AARCH64_CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/platform/qemu-virt-riscv64/%.c.o: platform/qemu-virt-riscv64/%.c $(RISCV64_CONFIG_STAMP) $(ALL_HEADERS)
	@mkdir -p $(dir $@)
	$(RISCV64_CC) $(RISCV64_CFLAGS) -c $< -o $@

.PHONY: all single-header check check-modules check-single-header \
	check-modules-x86_64 check-modules-aarch64 check-modules-riscv64 \
	check-single-header-x86_64 check-single-header-aarch64 check-single-header-riscv64 \
	smoke-x86_64 smoke-aarch64 smoke-riscv64 clean FORCE

all: check

# 发布生成器必须每次运行；不依赖 build 目录中的旧产物。
single-header:
	@mkdir -p $(dir $(SINGLE_HEADER))
	$(PYTHON) tools/amalgamate.py --output $(SINGLE_HEADER)
	@cp linker/kb_boot.ld $(SINGLE_LINKER_FRAGMENT)
	@cp linker/kb_boot_aarch64.ld $(SINGLE_AARCH64_LINKER_FRAGMENT)
	@cp linker/kb_boot_riscv64.ld $(SINGLE_RISCV64_LINKER_FRAGMENT)

check-modules-x86_64: $(X86_64_OBJS)
	@echo "kb x86_64 modular compile check: OK"

check-modules-aarch64: $(AARCH64_OBJS)
	@echo "kb aarch64 modular compile check: OK"

check-modules-riscv64: $(RISCV64_OBJS)
	@echo "kb riscv64 modular compile check: OK"

MODULE_CHECKS :=
ifneq (,$(filter x86_64,$(KB_ARCHES)))
MODULE_CHECKS += check-modules-x86_64
endif
ifneq (,$(filter aarch64,$(KB_ARCHES)))
MODULE_CHECKS += check-modules-aarch64
endif
ifneq (,$(filter riscv64,$(KB_ARCHES)))
MODULE_CHECKS += check-modules-riscv64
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

check-single-header-riscv64: single-header $(RISCV64_CONFIG_STAMP)
	@mkdir -p $(dir $(BUILD_DIR)/obj/kb_single_header.o)
	$(RISCV64_CC) $(RISCV64_CFLAGS) -DKB_IMPLEMENTATION -x c -c $(SINGLE_HEADER) -o $(BUILD_DIR)/obj/kb_single_header.riscv64.o
	@echo "kb riscv64 single-header compile check: OK"

SINGLE_HEADER_CHECKS :=
ifneq (,$(filter x86_64,$(KB_ARCHES)))
SINGLE_HEADER_CHECKS += check-single-header-x86_64
endif
ifneq (,$(filter aarch64,$(KB_ARCHES)))
SINGLE_HEADER_CHECKS += check-single-header-aarch64
endif
ifneq (,$(filter riscv64,$(KB_ARCHES)))
SINGLE_HEADER_CHECKS += check-single-header-riscv64
endif

check-single-header: $(SINGLE_HEADER_CHECKS)

check: check-modules check-single-header

# 可选的 QEMU smoke 测试（需要对应 qemu-system-*）。
smoke-x86_64: single-header
	@X86_64_CC="$(CC)" BUILD_DIR="$(BUILD_DIR)" \
		KTYPES_INCLUDE="$(KTYPES_INCLUDE)" QEMU_X86_64="$(QEMU_X86_64)" \
		sh tests/x86_64-smoke/run.sh

smoke-aarch64: single-header
	@AARCH64_CC="$(AARCH64_CC)" BUILD_DIR="$(BUILD_DIR)" \
		KTYPES_INCLUDE="$(KTYPES_INCLUDE)" QEMU="$(QEMU)" \
		sh tests/aarch64-smoke/run.sh

smoke-riscv64: single-header
	@RISCV64_CC="$(RISCV64_CC)" RISCV64_OBJCOPY="$(RISCV64_OBJCOPY)" \
		BUILD_DIR="$(BUILD_DIR)" KTYPES_INCLUDE="$(KTYPES_INCLUDE)" \
		QEMU_RISCV64="$(QEMU_RISCV64)" sh tests/riscv64-smoke/run.sh

FORCE:

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
