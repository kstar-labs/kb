#!/bin/sh
# Build and run the AArch64 QEMU smoke matrix.
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD_DIR=${BUILD_DIR:-"$ROOT/build"}
KTYPES_INCLUDE=${KTYPES_INCLUDE:-"$ROOT/../ktypes/include"}
CC=${AARCH64_CC:-aarch64-linux-gnu-gcc}
OBJCOPY=${AARCH64_OBJCOPY:-aarch64-linux-gnu-objcopy}
QEMU=${QEMU:-qemu-system-aarch64}
OUT="$BUILD_DIR/aarch64-smoke"

mkdir -p "$OUT"

CFLAGS_COMMON="-std=gnu11 -O2 -g -Wall -Wextra -Werror -ffreestanding
  -fno-builtin -fno-common -fno-pic -fno-pie -mgeneral-regs-only
  -march=armv8-a -mno-outline-atomics -ffixed-x18
  -fno-asynchronous-unwind-tables -fno-unwind-tables -nostdinc
  -I$BUILD_DIR/single-header -I$KTYPES_INCLUDE
  -DKB_CONFIG_DEBUG=1 -DKB_CONFIG_CPU_COUNT=2"

LDFLAGS_COMMON="-nostdlib -nostartfiles -nodefaultlibs -no-pie
  -Wl,-L,$BUILD_DIR/single-header
  -Wl,-T,$ROOT/tests/aarch64-smoke/link.ld
  -Wl,--defsym,KB_LOAD_BASE=0x40080000
  -Wl,--build-id=none -Wl,--no-warn-rwx-segments -Wl,-z,max-page-size=0x1000"

build_variant() {
    name=$1
    vhe=$2
    vma=$3
    $CC $CFLAGS_COMMON -DKB_CONFIG_AARCH64_VHE=$vhe \
        -c "$ROOT/tests/aarch64-smoke/main.c" -o "$OUT/$name.o"
    $CC $LDFLAGS_COMMON -Wl,--defsym,KB_VMA_OFFSET=$vma \
        -o "$OUT/$name.elf" "$OUT/$name.o"
    $OBJCOPY -O binary "$OUT/$name.elf" "$OUT/$name.bin"
}

run_variant() {
    name=$1
    machine=$2
    cpu=$3
    shift 3

    log="$OUT/$name.log"
    if ! timeout 15 "$QEMU" -machine "$machine" -cpu "$cpu" -smp 2 -m 256M \
        -display none -monitor none -no-reboot -serial stdio \
        "$@" -kernel "$OUT/$name.bin" >"$log" 2>&1; then
        echo "FAIL: $name [$machine/$cpu] (QEMU exited non-zero or timed out)"
        cat "$log"
        exit 1
    fi
    if ! grep -q 'TEST: PASS' "$log" || grep -q 'TEST: FAIL' "$log"; then
        echo "FAIL: $name [$machine/$cpu] (missing PASS marker)"
        cat "$log"
        exit 1
    fi
    echo "PASS: $name [$machine/$cpu]"
}

build_variant low 0 0
build_variant low-vhe 1 0
build_variant high 0 0xffff000000000000
build_variant high-vhe 1 0xffff000000000000
build_variant high-2m 0 0xffff000000200000

run_variant low "virt" "cortex-a53"
run_variant low "virt,virtualization=on" "cortex-a53"
run_variant low-vhe "virt" "cortex-a53"
run_variant low-vhe "virt,virtualization=on" "cortex-a53"
run_variant low-vhe "virt,virtualization=on" "max"
run_variant high "virt" "cortex-a53"
run_variant high "virt,virtualization=on" "cortex-a53"
run_variant high-vhe "virt,virtualization=on" "max"
run_variant high-2m "virt" "cortex-a53"
run_variant high-2m "virt,virtualization=on" "cortex-a53"
run_variant high-2m "virt,virtualization=on" "max"

echo "[host] AArch64 QEMU smoke matrix passed"
