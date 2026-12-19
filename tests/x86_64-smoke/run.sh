#!/bin/sh
# Build and run the x86_64 QEMU q35 smoke matrix.
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BUILD_DIR=${BUILD_DIR:-"$ROOT/build"}
KTYPES_INCLUDE=${KTYPES_INCLUDE:-"$ROOT/../ktypes/include"}
CC=${X86_64_CC:-gcc}
QEMU=${QEMU_X86_64:-qemu-system-x86_64}
OUT="$BUILD_DIR/x86_64-smoke"

mkdir -p "$OUT"

CFLAGS_COMMON="-std=gnu11 -O2 -g -Wall -Wextra -Werror -ffreestanding
  -fno-builtin -fno-common -fno-pic -fno-pie -mno-red-zone
  -mno-mmx -mno-sse -mno-sse2 -mno-80387
  -fno-asynchronous-unwind-tables -fno-unwind-tables -nostdinc
  -I$BUILD_DIR/single-header -I$KTYPES_INCLUDE
  -DKB_CONFIG_DEBUG=1 -DKB_CONFIG_CPU_COUNT=2"

LDFLAGS_COMMON="-nostdlib -nostartfiles -nodefaultlibs -no-pie
  -Wl,-L,$BUILD_DIR/single-header
  -Wl,-T,$ROOT/tests/x86_64-smoke/link.ld
  -Wl,--defsym,KB_LOAD_BASE=0x200000
  -Wl,--build-id=none -Wl,--no-warn-rwx-segments -Wl,-z,max-page-size=0x1000"

build_variant() {
    name=$1
    model=$2
    vma=$3
    $CC $CFLAGS_COMMON -mcmodel=$model \
        -c "$ROOT/tests/x86_64-smoke/main.c" -o "$OUT/$name.o"
    $CC $LDFLAGS_COMMON -Wl,--defsym,KB_VMA_OFFSET=$vma \
        -o "$OUT/$name.elf" "$OUT/$name.o"
}

run_variant() {
    name=$1
    shift

    log="$OUT/$name.log"
    if ! timeout 15 "$QEMU" -machine q35 -cpu max -smp 2 -m 256M \
        -display none -monitor none -no-reboot -serial stdio \
        "$@" -kernel "$OUT/$name.elf" >"$log" 2>&1; then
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

build_variant low small 0
build_variant high large 0xffff800000000000
build_variant high-2m large 0xffff800000200000

run_variant low
run_variant high
run_variant high-2m

echo "[host] x86_64 QEMU smoke matrix passed"
