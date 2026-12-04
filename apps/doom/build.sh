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

# IWAD original de DOOM 1.8 shareware (primeiro episódio).
curl -fsSL --max-time 120 \
    https://www.gamers.org/pub/idgames/idstuff/doom/doom-1.8.wad.gz \
    -o "$work/doom1.wad.gz"
sha256sum --check <<< "58cf6a563b631a47561630afa6276d853c27079342f7969ec3006965da8557a1  $work/doom1.wad.gz"
gzip -dc "$work/doom1.wad.gz" > "$work/doom1.wad"

# Converte o WAD em objeto ELF ARM via assembly com .incbin.
# O objcopy binario gera maquina 0 que o linker ARM rejeita;
# o assembler da toolchain produz um objeto ARM valido.
cat > "$work/iwad.s" <<ASM
    .section .rodata
    .global _binary_iwad_start
    .global _binary_iwad_end
_binary_iwad_start:
    .incbin "$work/doom1.wad"
_binary_iwad_end:
ASM
"$ARM_GCC" -c -o "$work/iwad.o" "$work/iwad.s"

# Extrai os fontes do doomgeneric.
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
    "$work/iwad.o" \
    -Wl,--start-group "$musl/lib/libc.a" -lgcc -Wl,--end-group "$musl/lib/crtn.o"
cp "$work/doom-arm32" "$root/apps/doom/doom-arm32"
cp "$work/LICENSE" "$root/apps/doom/LICENSE"
file "$root/apps/doom/doom-arm32"
