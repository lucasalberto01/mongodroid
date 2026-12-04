#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.."
source build/profile.sh

"$ARM_GCC" -std=gnu11 -Os "${arm_flags[@]}" -fno-pie -fwrapv \
  -ffunction-sections -fdata-sections -D_GNU_SOURCE -isystem "$MUSL_ARM_PREFIX/include" \
  -nostdlib -static -Wl,--gc-sections -Wl,-s \
  -o apps/kgsl-probe/kgsl-probe-arm32 \
  "$MUSL_ARM_PREFIX/lib/crt1.o" "$MUSL_ARM_PREFIX/lib/crti.o" \
  apps/kgsl-probe/kgsl_probe.c apps/kgsl-probe/kgsl_circle.c \
  -Wl,--start-group "$MUSL_ARM_PREFIX/lib/libc.a" -lgcc -Wl,--end-group \
  "$MUSL_ARM_PREFIX/lib/crtn.o"
file apps/kgsl-probe/kgsl-probe-arm32
