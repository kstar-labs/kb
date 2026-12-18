# kboot-lab：当前阶段只做 x86_64 源文件的 freestanding 编译检查。
# 完整启动链接/运行由消费方（当前为 kt-demo 的 kb 原型集成）验证。
.DEFAULT_GOAL := check

CC ?= gcc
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

KB_C := \
	arch/x86_64/boot.c \
	arch/x86_64/ap.c \
	arch/x86_64/debug.c \
	arch/x86_64/power.c
KB_ASM := \
	arch/x86_64/entry.S \
	arch/x86_64/ap_trampoline.S

KB_OBJS := $(patsubst %.c,$(BUILD_DIR)/obj/%.c.o,$(KB_C))
KB_ASM_OBJS := $(patsubst %.S,$(BUILD_DIR)/obj/%.S.o,$(KB_ASM))
DEPS := $(KB_OBJS:.o=.d) $(KB_ASM_OBJS:.o=.d)

# 配置变化时自动重建；.DEFAULT_GOAL 在顶部显式指定，避免让此规则成为默认目标。
CONFIG_STAMP := $(BUILD_DIR)/config.stamp

$(CONFIG_STAMP): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(CC)' '$(CFLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(BUILD_DIR)/obj/%.c.o: %.c $(CONFIG_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/%.S.o: %.S $(CONFIG_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: all check clean FORCE

all: check

check: $(KB_OBJS) $(KB_ASM_OBJS)
	@echo "kb x86_64 compile check: OK"

FORCE:

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
