#!/usr/bin/env bash
# verify_boot.sh - desempacota a imagem do perfil e compara com as fontes
set -e
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."

source build/profile.sh
if [[ ! -s "artifacts/$image_name" || ! -s artifacts/work/rootfs.cpio.gz ]]; then
  echo "Imagem ou ramdisk ausente. Rode make build primeiro." >&2
  exit 1
fi
OUT=$(mktemp -d)
trap 'rm -rf -- "$OUT"' EXIT

echo "================ CABECALHO DO NOSSO BOOT.IMG ================"
python3 "$MKBOOTIMG_DIR/unpack_bootimg.py" --boot_img "artifacts/$image_name" --out "$OUT"

echo
echo "================ COMPARACOES BYTE A BYTE ================"
cmp "$OUT/kernel" "$STOCK_BOOT_DIR/kernel"
cmp "$OUT/dtb" "$STOCK_BOOT_DIR/dtb"
cmp "$OUT/ramdisk" artifacts/work/rootfs.cpio.gz
echo "Kernel, DTB e ramdisk conferidos."

echo
echo "================ TIPOS ================"
file "$OUT/kernel" "$OUT/ramdisk" "$OUT/dtb"

echo
echo "================ RAMDISK (conteudo) ================"
gpu_args=()
if [[ $profile == samsung/sm-a015m ]]; then
  gpu_args=("$GPU_FIRMWARE_MANIFEST")
fi
python3 build/validate_cpio.py "$OUT/ramdisk" "${gpu_args[@]}"
echo "DONE"
