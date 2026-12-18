# kboot-lab：模块化源码检查 + 发布用单头生成。
# 完整启动链接/运行由消费方（当前为 kt-demo）验证。
.DEFAULT_GOAL := check

CC ?= gcc
PYTHON ?= python3
BUILD_DIR ?= build
KTYPES_INCLUDE ?= ../ktypes/include
KB_CONFIG_DEBUG ?= 0
KB_CONFIG_CPU_COUNT ?= 4

CFLAGS ?= -std=gnu11 -O2 -g
CFLAGS += -Wall -Wextra -Werror -ffreestanding -fno-builtin
CFLAGS += -fno-tree-loop-distribute-patterns
CFLAGS += -fno-stack-protector -fno-stack-clash-protection -fno-common
CFLAGS += -fno-pic -fno-pie -mcmodel=small -mno-red-zone
CFLAGS += -mno-mmx -mno-sse -mno-sse2 -mno-80387
CFLAGS += -fno-asynchronous-unwind-tables -fno-unwind-tables
CFLAGS += -nostdinc -Iinclude -I$(KTYPES_INCLUDE)
CFLAGS += -DKB_CONFIG_DEBUG=$(KB_CONFIG_DEBUG)
CFLAGS += -DKB_CONFIG_CPU_COUNT=$(KB_CONFIG_CPU_COUNT)
CFLAGS += -MMD -MP

KB_PUBLIC_HEADERS := \
	include/kb/config.h \
	include/kb/kb.h \
	include/kb/debug.h \
	include/kb/x86_64.h
KB_INTERNAL_HEADERS := \
	arch/x86_64/io.h \
	arch/x86_64/multiboot.h \
	arch/x86_64/internal.h
KB_C := \
	arch/x86_64/debug.c \
	arch/x86_64/boot.c \
	arch/x86_64/ap.c \
	arch/x86_64/power.c
KB_ASM := \
	arch/x86_64/entry.S \
	arch/x86_64/ap_trampoline.S

KB_OBJS := $(patsubst %.c,$(BUILD_DIR)/obj/%.c.o,$(KB_C))
KB_ASM_OBJS := $(patsubst %.S,$(BUILD_DIR)/obj/%.S.o,$(KB_ASM))
DEPS := $(KB_OBJS:.o=.d) $(KB_ASM_OBJS:.o=.d)

SINGLE_HEADER := $(BUILD_DIR)/single-header/kb.h
SINGLE_LINKER_FRAGMENT := $(BUILD_DIR)/single-header/kb_boot.ld

# 配置变化时自动重建；.DEFAULT_GOAL 在顶部显式指定，避免让此规则成为默认目标。
CONFIG_STAMP := $(BUILD_DIR)/config.stamp

$(CONFIG_STAMP): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(CC)' '$(CFLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(KB_OBJS) $(KB_ASM_OBJS): $(KB_PUBLIC_HEADERS) $(KB_INTERNAL_HEADERS)

$(BUILD_DIR)/obj/%.c.o: %.c $(CONFIG_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/%.S.o: %.S $(CONFIG_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: all single-header check check-modules check-single-header clean FORCE

all: check

# 发布生成器必须每次运行；不依赖 build 目录中的旧产物。
single-header:
	@mkdir -p $(dir $(SINGLE_HEADER))
	$(PYTHON) tools/amalgamate.py --output $(SINGLE_HEADER)
	@cp linker/kb_boot.ld $(SINGLE_LINKER_FRAGMENT)

check: check-modules check-single-header

check-modules: $(KB_OBJS) $(KB_ASM_OBJS)
	@echo "kb x86_64 modular compile check: OK"

check-single-header: single-header $(CONFIG_STAMP)
	@mkdir -p $(dir $(BUILD_DIR)/obj/kb_single_header.o)
	$(CC) $(CFLAGS) -DKB_IMPLEMENTATION -x c -c $(SINGLE_HEADER) -o $(BUILD_DIR)/obj/kb_single_header.o
	@echo "kb x86_64 single-header compile check: OK"

FORCE:

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
