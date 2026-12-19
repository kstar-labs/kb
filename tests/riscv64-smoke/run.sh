#!/bin/sh
# Build and run the RISC-V 64 QEMU smoke matrix.
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD_DIR=${BUILD_DIR:-"$ROOT/build"}
KTYPES_INCLUDE=${KTYPES_INCLUDE:-"$ROOT/../ktypes/include"}
CC=${RISCV64_CC:-$(command -v riscv64-linux-gnu-gcc 2>/dev/null || command -v riscv64-linux-musl-gcc 2>/dev/null || echo riscv64-linux-gnu-gcc)}
OBJCOPY=${RISCV64_OBJCOPY:-$(command -v riscv64-linux-gnu-objcopy 2>/dev/null || command -v riscv64-linux-musl-objcopy 2>/dev/null || echo riscv64-linux-gnu-objcopy)}
QEMU=${QEMU_RISCV64:-qemu-system-riscv64}
OUT="$BUILD_DIR/riscv64-smoke"

mkdir -p "$OUT"

CFLAGS_COMMON="-std=gnu11 -O2 -g -Wall -Wextra -Werror -ffreestanding
  -fno-builtin -fno-common -fno-pic -fno-pie -march=rv64imac -mabi=lp64
  -mcmodel=medany -mno-relax -msmall-data-limit=0
  -fno-asynchronous-unwind-tables -fno-unwind-tables -nostdinc
  -I$BUILD_DIR/single-header -I$KTYPES_INCLUDE
  -DKB_CONFIG_DEBUG=1 -DKB_CONFIG_CPU_COUNT=2"

LDFLAGS_COMMON="-nostdlib -nostartfiles -nodefaultlibs -no-pie
  -Wl,-L,$BUILD_DIR/single-header
  -Wl,-T,$ROOT/tests/riscv64-smoke/link.ld
  -Wl,--defsym,KB_LOAD_BASE=0x80200000
  -Wl,--defsym,KB_PHYS_MAP_BASE=0
  -Wl,--defsym,KB_PHYS_MAP_END=0x90000000
  -Wl,--no-relax
  -Wl,--build-id=none -Wl,-z,max-page-size=0x1000"

build_variant() {
    name=$1
    vma=$2
    $CC $CFLAGS_COMMON -DKB_CONFIG_PLATFORM_RAM_BASE=0x80000000 \
        -DKB_CONFIG_PLATFORM_RAM_SIZE=0x10000000 \
        -c "$ROOT/tests/riscv64-smoke/main.c" -o "$OUT/$name.o"
    $CC $LDFLAGS_COMMON -Wl,--defsym,KB_VMA_OFFSET=$vma \
        -o "$OUT/$name.elf" "$OUT/$name.o"
    $OBJCOPY -O binary "$OUT/$name.elf" "$OUT/$name.bin"
}

run_variant() {
    name=$1
    shift

    log="$OUT/$name.log"
    if ! timeout 15 "$QEMU" -machine virt -cpu rv64 -smp 2 -m 256M \
        -bios default -display none -monitor none -no-reboot -serial stdio \
        "$@" -kernel "$OUT/$name.bin" >"$log" 2>&1; then
        echo "FAIL: $name (QEMU exited non-zero or timed out)"
        cat "$log"
        exit 1
    fi
    if ! grep -q 'TEST: PASS' "$log" || grep -q 'TEST: FAIL' "$log"; then
        echo "FAIL: $name (missing PASS marker)"
        cat "$log"
        exit 1
    fi
    echo "PASS: $name"
}

build_variant low 0
build_variant high 0xffffffc000000000
build_variant high-2m 0xffffffc000200000

run_variant low
run_variant high
run_variant high-2m

echo "[host] RISC-V 64 QEMU smoke matrix passed"
