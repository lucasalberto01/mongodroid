#!/usr/bin/env bash
set -euo pipefail
if [[ $# != 1 ]]; then
  echo "Uso: bash $0 /caminho/AP_A015MUBS5CWI3_....tar.md5" >&2
  exit 2
fi
archive=$(realpath -- "$1")
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../.."
HELLO_DEVICE=samsung/sm-a015m
source build/profile.sh

if [[ -e "$inputs/boot.img" || -e "$STOCK_BOOT_DIR" ]]; then
  echo "Já existe boot extraído em $inputs ou $STOCK_BOOT_DIR." >&2
  exit 1
fi
mkdir -p "$inputs" "$(dirname -- "$STOCK_BOOT_DIR")"
stage=$(mktemp -d "$inputs/.boot.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
tar -xOf "$archive" boot.img.lz4 | lz4 -dc > "$stage/boot.img"
(cd "$stage"; sha256sum -c <<< "3b43a1da540b27ac34a7a86e64be934e901ca9cbc4a689c7e1d93dd8d55f3861  boot.img")
python3 "$MKBOOTIMG_DIR/unpack_bootimg.py" --boot_img "$stage/boot.img" --out "$stage/boot-unpacked"
test -s "$stage/boot-unpacked/kernel"
test -s "$stage/boot-unpacked/dtb"
mv -T -- "$stage/boot-unpacked" "$STOCK_BOOT_DIR"
mv -T -- "$stage/boot.img" "$inputs/boot.img"
