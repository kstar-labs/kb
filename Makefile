# kboot-lab：单头 kb 的 freestanding 编译检查。
# 完整启动链接/运行由消费方（当前为 kt-demo）验证。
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

KB_OBJ := $(BUILD_DIR)/obj/kb.o
CONFIG_STAMP := $(BUILD_DIR)/config.stamp

$(CONFIG_STAMP): FORCE
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(CC)' '$(CFLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(KB_OBJ): include/kb.h $(CONFIG_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DKB_IMPLEMENTATION -x c -c include/kb.h -o $@

.PHONY: all check clean FORCE

all: check

check: $(KB_OBJ)
	@echo "kb x86_64 single-header compile check: OK"

FORCE:

clean:
	rm -rf $(BUILD_DIR)

-include $(BUILD_DIR)/obj/kb.d
