#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.."
root=$PWD
source build/profile.sh
revision=e257a09527062bfb986b6e5e0780839b6cbd5b71
musl=$MUSL_ARM_PREFIX

if [[ ! -d "$DOOMGENERIC_DIR" ]]; then
    git clone https://github.com/ozkl/doomgeneric.git "$DOOMGENERIC_DIR"
fi

work=$(mktemp -d)
trap 'rm -r -- "$work"' EXIT
git -C "$DOOMGENERIC_DIR" archive "$revision" | tar -x -C "$work"
cd "$work/doomgeneric"
objects=$(make -s print)
objects=${objects#OBJS: }
sources=()
for object in $objects; do
    name=${object#build/}
    [[ $name == doomgeneric_xlib.o ]] || sources+=("${name%.o}.c")
done

"$ARM_GCC" -std=gnu11 -Os "${arm_flags[@]}" -fwrapv -fno-pie \
    -ffunction-sections -fdata-sections -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE \
    -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -I . -isystem "$musl/include" \
    -nostdlib -static -Wl,--gc-sections -Wl,-s -o "$work/doom-arm32" \
    "$musl/lib/crt1.o" "$musl/lib/crti.o" "${sources[@]}" \
    "$root/apps/doom/doomgeneric_mongodroid.c" \
    -Wl,--start-group "$musl/lib/libc.a" -lgcc -Wl,--end-group "$musl/lib/crtn.o"
cp "$work/doom-arm32" "$root/apps/doom/doom-arm32"
cp "$work/LICENSE" "$root/apps/doom/LICENSE"
file "$root/apps/doom/doom-arm32"
